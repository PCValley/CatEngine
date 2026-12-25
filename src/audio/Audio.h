#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pv {

// The sound shapes of the chiptune synth.
enum class Wave { Square = 0, Triangle = 1, Noise = 2 };

// One part of a sound effect: a pitch sweep from f0 to f1 (Hz) over dur seconds, fading out,
// starting `delay` seconds after the effect begins.
struct Tone {
    Wave wave;
    double f0;
    double f1;
    double dur;
    double vol;
    double delay;
    double vibRate = 0;    // vibrato speed in Hz (0 for none)
    double vibDepth = 0;   // vibrato depth as a fraction of the pitch
    double breath = 0;     // how much noise is mixed in, 0 to 1
    double formant = 0;    // band-pass centre in Hz for a vowel-like colour (0 for none)
};

// One voice of a music track: one note per step, "C4", "A#3", "-" for a rest, "x" for a noise hit, or "~" to hold
// the note before it for one more step. A note on its own fades over its step; a held note fades out over all of its
// steps, so it rings out instead of stopping short.
struct Voice {
    Wave wave;
    double vol;
    std::vector<std::string> steps;
    // Filled in by Audio::defineTrack: for each step, the step its note started on, and that note's length in steps.
    std::vector<size_t> noteStart;
    std::vector<size_t> noteLength;
};

// A music track loops over its steps. Each step is a sixteenth note at the track's tempo. A track played `once`
// stops after one pass instead, and a track asked for while it plays starts when it ends, so it is never cut off.
struct Track {
    double bpm;
    std::vector<Voice> voices;
    bool once = false;
};

// The synth. Music and effects are mixed into interleaved stereo 16-bit audio by render().
// The public functions may be called from the game thread while the output thread renders.
class Audio {
public:
    Audio();
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    // True when an audio output is open, so sound can be heard.
    bool active() const;

    void defineSound(const std::string& name, std::vector<Tone> tones);
    void playSound(const std::string& name);

    void defineTrack(const std::string& name, Track track);
    // Starts a track, looping. An empty name stops the music. While a `once` track is still playing, the new track
    // waits and starts when it ends.
    void playTrack(const std::string& name);

    void setMusicOn(bool on);
    void setSoundOn(bool on);

    // Renders `frames` stereo frames into `out` (2 * frames samples).
    void render(int16_t* out, int frames);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Parses a note name such as "C4" or "A#3" into a frequency in Hz, or 0 for a rest.
double noteFrequency(const std::string& note);

}  // namespace pv
