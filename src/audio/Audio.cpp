#include "audio/Audio.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

#include "audio/AudioOutput.h"

namespace pv {

namespace {

constexpr double kRate = 44100.0;
constexpr double kMusicLevel = 0.22;
constexpr double kSoundLevel = 0.45;

// One sample of a wave at a phase in [0, 1). Noise ignores the phase and is drawn elsewhere.
double waveSample(Wave wave, double phase) {
    switch (wave) {
        case Wave::Square: return phase < 0.5 ? 1.0 : -1.0;
        case Wave::Triangle: return 1.0 - 4.0 * std::fabs(phase - 0.5);
        case Wave::Noise: return 0.0;
    }
    return 0.0;
}

}  // namespace

double noteFrequency(const std::string& note) {
    if (note.size() < 2 || note == "-") return 0.0;
    static const int kSemitones[7] = {9, 11, 0, 2, 4, 5, 7};  // A B C D E F G
    int letter = note[0] - 'A';
    if (letter < 0 || letter > 6) return 0.0;
    int semitone = kSemitones[letter];
    size_t i = 1;
    if (i < note.size() && note[i] == '#') {
        semitone += 1;
        ++i;
    }
    if (i >= note.size()) return 0.0;
    int octave = note[i] - '0';
    if (octave < 0 || octave > 9) return 0.0;
    // Midi note numbers: A4 is 69.
    int midi = (octave + 1) * 12 + semitone;
    return 440.0 * std::pow(2.0, (midi - 69) / 12.0);
}

struct Audio::Impl {
    struct Playing {
        Tone tone;
        double start;  // in samples, from the start of the output
        double phase;
        double noise;  // the current value of a noise tone
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;  // band-pass filter memory
    };

    std::unique_ptr<AudioOutput> output;
    std::mutex mutex;
    std::map<std::string, std::vector<Tone>> sounds;
    std::map<std::string, Track> tracks;
    Track track;
    bool hasTrack = false;
    std::string trackName;
    std::string nextName;   // the track to play when a `once` track ends
    double trackPos = 0;  // samples since the track started
    std::vector<double> voicePhase;
    std::vector<uint32_t> noiseSeed;
    std::vector<double> noiseValue;
    std::vector<Playing> effects;
    double now = 0;  // samples rendered so far
    bool musicOn = true;
    bool soundOn = true;
    uint32_t rng = 12345;

    // A band-pass filter (RBJ cookbook) at `centre` Hz, with the filter memory kept per effect.
    double bandPass(Playing& p, double x, double centre) {
        const double q = 4.0;
        double w0 = 2.0 * 3.14159265358979 * std::min(centre, kRate * 0.45) / kRate;
        double alpha = std::sin(w0) / (2.0 * q);
        double a0 = 1.0 + alpha;
        double b0 = alpha / a0, b2 = -alpha / a0;
        double a1 = -2.0 * std::cos(w0) / a0, a2 = (1.0 - alpha) / a0;
        double y = b0 * x + b2 * p.x2 - a1 * p.y1 - a2 * p.y2;
        p.x2 = p.x1;
        p.x1 = x;
        p.y2 = p.y1;
        p.y1 = y;
        return y * 2.0;
    }

    // Samples in one pass of the current track: its longest voice.
    double passLength() const {
        size_t steps = 0;
        for (const Voice& v : track.voices) steps = std::max(steps, v.steps.size());
        return steps * kRate * 60.0 / track.bpm / 4.0;
    }

    // Starts track `name` from its beginning. The caller holds the mutex. `name` is a copy, as it may be nextName,
    // which this clears.
    void startTrack(std::string name) {
        trackName = name;
        nextName.clear();
        hasTrack = false;
        if (name.empty()) return;
        auto it = tracks.find(name);
        if (it == tracks.end()) return;
        track = it->second;
        hasTrack = true;
        trackPos = 0;
        voicePhase.assign(track.voices.size(), 0.0);
        noiseSeed.assign(track.voices.size(), 1u);
        noiseValue.assign(track.voices.size(), 0.0);
        for (size_t v = 0; v < track.voices.size(); ++v) {
            noiseSeed[v] = 2654435761u * static_cast<uint32_t>(v + 1);
        }
    }

    double randomNoise(uint32_t& seed) {
        seed = seed * 1664525u + 1013904223u;
        return ((seed >> 8) & 0xFFFF) / 32768.0 - 1.0;
    }
};

Audio::Audio() : impl_(std::make_unique<Impl>()) {
    impl_->output = openAudioOutput([this](int16_t* out, int frames) { render(out, frames); });
}

Audio::~Audio() {
    // Stop the output before the synth it reads from is torn down.
    impl_->output.reset();
}

bool Audio::active() const {
    return impl_->output != nullptr;
}

void Audio::defineSound(const std::string& name, std::vector<Tone> tones) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->sounds[name] = std::move(tones);
}

void Audio::playSound(const std::string& name) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->soundOn) return;
    auto it = impl_->sounds.find(name);
    if (it == impl_->sounds.end()) return;
    for (const Tone& t : it->second) {
        Impl::Playing p;
        p.tone = t;
        p.start = impl_->now;
        p.phase = 0;
        p.noise = 0;
        impl_->effects.push_back(p);
    }
}

void Audio::defineTrack(const std::string& name, Track track) {
    // Work out once where each held note ("~") starts and how long it lasts, so render() doesn't have to.
    for (Voice& v : track.voices) {
        const size_t n = v.steps.size();
        v.noteStart.assign(n, 0);
        v.noteLength.assign(n, 1);
        for (size_t i = 0; i < n; ++i) {
            v.noteStart[i] = (v.steps[i] == "~" && i > 0) ? v.noteStart[i - 1] : i;
            v.noteLength[v.noteStart[i]] = i - v.noteStart[i] + 1;
        }
    }
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->tracks[name] = std::move(track);
}

void Audio::playTrack(const std::string& name) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    Impl& s = *impl_;
    if (name == s.trackName) {
        s.nextName.clear();
        return;
    }
    // A `once` track plays to its end, as long as it can be heard: with the music off, or with no audio output to
    // play it, it would never end, so it gives way at once.
    if (s.hasTrack && s.track.once && s.musicOn && s.output && s.trackPos < s.passLength()) {
        s.nextName = name;
        return;
    }
    s.startTrack(name);
}

void Audio::setMusicOn(bool on) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->musicOn = on;
}

void Audio::setSoundOn(bool on) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->soundOn = on;
}

void Audio::render(int16_t* out, int frames) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    Impl& s = *impl_;
    for (int i = 0; i < frames; ++i) {
        double mix = 0;

        if (s.hasTrack && s.musicOn && !s.track.voices.empty()) {
            double stepLen = kRate * 60.0 / s.track.bpm / 4.0;
            for (size_t v = 0; v < s.track.voices.size(); ++v) {
                const Voice& voice = s.track.voices[v];
                if (voice.steps.empty()) continue;
                size_t step = static_cast<size_t>(s.trackPos / stepLen) % voice.steps.size();
                double inStep = std::fmod(s.trackPos, stepLen) / stepLen;
                // A held note ("~") goes on sounding the note it started as.
                const size_t first = voice.noteStart[step];
                const size_t length = voice.noteLength[first];
                const std::string& note = voice.steps[first];
                // A note on its own fades over its step. A held one fades out over all its steps, down to nothing.
                double env = 1.0 - 0.75 * inStep;
                if (length > 1) env = 1.0 - ((step - first) + inStep) / static_cast<double>(length);
                if (note == "-" || note == "~" || note.empty()) continue;
                if (voice.wave == Wave::Noise) {
                    // A noise hit: a new random value for every step it starts.
                    if (step == first && inStep < 1.0 / 64.0) s.noiseValue[v] = s.randomNoise(s.noiseSeed[v]);
                    mix += s.noiseValue[v] * voice.vol * env * kMusicLevel;
                    continue;
                }
                double freq = noteFrequency(note);
                if (freq <= 0) continue;
                s.voicePhase[v] += freq / kRate;
                if (s.voicePhase[v] >= 1.0) s.voicePhase[v] -= std::floor(s.voicePhase[v]);
                mix += waveSample(voice.wave, s.voicePhase[v]) * voice.vol * env * kMusicLevel;
            }
            s.trackPos += 1;
            if (s.track.once && s.trackPos >= s.passLength()) s.startTrack(s.nextName);
        }

        if (s.soundOn) {
            for (size_t e = 0; e < s.effects.size();) {
                Impl::Playing& p = s.effects[e];
                double t = (s.now - p.start) / kRate - p.tone.delay;
                if (t < 0) {
                    ++e;
                    continue;
                }
                if (t > p.tone.dur) {
                    s.effects[e] = s.effects.back();
                    s.effects.pop_back();
                    continue;
                }
                double frac = t / p.tone.dur;
                double freq = p.tone.f0 + (p.tone.f1 - p.tone.f0) * frac;
                // Vibrato wobbles the pitch; breath mixes in noise.
                if (p.tone.vibRate > 0) {
                    freq *= 1.0 + p.tone.vibDepth * std::sin(2.0 * 3.14159265358979 * p.tone.vibRate * t);
                }
                double env = (1.0 - frac) * p.tone.vol * kSoundLevel;
                if (p.tone.wave == Wave::Noise) {
                    // The noise steps at the rate of its pitch, so a sweep gives a rising hiss.
                    p.phase += freq / kRate;
                    if (p.phase >= 1.0) {
                        p.phase -= std::floor(p.phase);
                        p.noise = s.randomNoise(s.rng);
                    }
                    mix += p.noise * env;
                } else {
                    p.phase += freq / kRate;
                    if (p.phase >= 1.0) p.phase -= std::floor(p.phase);
                    double v = waveSample(p.tone.wave, p.phase);
                    if (p.tone.breath > 0) v = v * (1.0 - p.tone.breath) + p.tone.breath * 0.6 * s.randomNoise(s.rng);
                    if (p.tone.formant > 0) v = s.bandPass(p, v, p.tone.formant);
                    mix += v * env;
                }
                ++e;
            }
        }

        s.now += 1;
        // Soft clip, so loud overlapping sounds don't crackle.
        double v = std::tanh(mix);
        int16_t sample = static_cast<int16_t>(std::clamp(v, -1.0, 1.0) * 30000.0);
        out[2 * i] = sample;
        out[2 * i + 1] = sample;
    }
}

}  // namespace pv
