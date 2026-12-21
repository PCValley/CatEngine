#include "audio/AudioOutput.h"

#include "core/GameInfo.h"

#include <atomic>
#include <thread>
#include <vector>

#if defined(PV_HAVE_PULSE)
#include <pulse/error.h>
#include <pulse/simple.h>
#elif defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
#elif defined(__ANDROID__)
#include <aaudio/AAudio.h>
#include <chrono>
#include "platform/Android.h"
#elif defined(PV_PS4)
#include <orbis/AudioOut.h>
#include <orbis/UserService.h>
#endif

namespace pv {

namespace {

constexpr int kRate = 44100;
constexpr int kFrames = 1024;  // about 23 ms per buffer

#if defined(PV_HAVE_PULSE)

// Plays through PulseAudio (and so through PipeWire, which speaks the same protocol).
class PulseOutput : public AudioOutput {
public:
    explicit PulseOutput(RenderFn render) : render_(std::move(render)) {
        pa_sample_spec spec{};
        spec.format = PA_SAMPLE_S16LE;
        spec.rate = kRate;
        spec.channels = 2;
        int error = 0;
        pa_ = pa_simple_new(nullptr, gameInfo().name.c_str(), PA_STREAM_PLAYBACK, nullptr, "game", &spec, nullptr, nullptr, &error);
        if (!pa_) return;
        thread_ = std::thread([this] { run(); });
    }

    bool valid() const { return pa_ != nullptr; }

    ~PulseOutput() override {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
        if (pa_) pa_simple_free(pa_);
    }

private:
    void run() {
        std::vector<int16_t> buffer(2 * kFrames);
        while (!stop_) {
            render_(buffer.data(), kFrames);
            int error = 0;
            if (pa_simple_write(pa_, buffer.data(), buffer.size() * sizeof(int16_t), &error) < 0) break;
        }
    }

    RenderFn render_;
    pa_simple* pa_ = nullptr;
    std::thread thread_;
    std::atomic<bool> stop_{false};
};

std::unique_ptr<AudioOutput> openPlatformOutput(RenderFn render) {
    auto out = std::make_unique<PulseOutput>(std::move(render));
    if (!out->valid()) return nullptr;
    return out;
}

#elif defined(_WIN32)

// Plays through the Windows wave output, which is part of Windows itself.
class WaveOutput : public AudioOutput {
public:
    explicit WaveOutput(RenderFn render) : render_(std::move(render)) {
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 2;
        format.nSamplesPerSec = kRate;
        format.wBitsPerSample = 16;
        format.nBlockAlign = 4;
        format.nAvgBytesPerSec = kRate * 4;
        if (waveOutOpen(&device_, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            device_ = nullptr;
            return;
        }
        for (int i = 0; i < kBuffers; ++i) {
            buffers_[i].resize(2 * kFrames);
            headers_[i] = WAVEHDR{};
            headers_[i].lpData = reinterpret_cast<LPSTR>(buffers_[i].data());
            headers_[i].dwBufferLength = static_cast<DWORD>(buffers_[i].size() * sizeof(int16_t));
        }
        thread_ = std::thread([this] { run(); });
    }

    bool valid() const { return device_ != nullptr; }

    ~WaveOutput() override {
        stop_ = true;
        if (device_) waveOutReset(device_);  // marks every buffer done, so the thread wakes up
        if (thread_.joinable()) thread_.join();
        if (device_) {
            for (int i = 0; i < kBuffers; ++i) {
                if (headers_[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(device_, &headers_[i], sizeof(WAVEHDR));
            }
            waveOutClose(device_);
        }
    }

private:
    static constexpr int kBuffers = 4;

    void run() {
        for (int i = 0;; i = (i + 1) % kBuffers) {
            WAVEHDR& header = headers_[i];
            if (header.dwFlags & WHDR_PREPARED) {
                while (!stop_ && !(header.dwFlags & WHDR_DONE)) Sleep(2);
                if (stop_) break;
                waveOutUnprepareHeader(device_, &header, sizeof(WAVEHDR));
            }
            render_(buffers_[i].data(), kFrames);
            waveOutPrepareHeader(device_, &header, sizeof(WAVEHDR));
            waveOutWrite(device_, &header, sizeof(WAVEHDR));
        }
    }

    RenderFn render_;
    HWAVEOUT device_ = nullptr;
    WAVEHDR headers_[kBuffers] = {};
    std::vector<int16_t> buffers_[kBuffers];
    std::thread thread_;
    std::atomic<bool> stop_{false};
};

std::unique_ptr<AudioOutput> openPlatformOutput(RenderFn render) {
    auto out = std::make_unique<WaveOutput>(std::move(render));
    if (!out->valid()) return nullptr;
    return out;
}

#elif defined(__APPLE__)

// Plays through Core Audio's queue API, which is part of macOS.
class CoreAudioOutput : public AudioOutput {
public:
    explicit CoreAudioOutput(RenderFn render) : render_(std::move(render)) {
        AudioStreamBasicDescription format{};
        format.mSampleRate = kRate;
        format.mFormatID = kAudioFormatLinearPCM;
        format.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
        format.mChannelsPerFrame = 2;
        format.mBitsPerChannel = 16;
        format.mBytesPerFrame = 4;
        format.mBytesPerPacket = 4;
        format.mFramesPerPacket = 1;
        if (AudioQueueNewOutput(&format, &CoreAudioOutput::fill, this, nullptr, nullptr, 0, &queue_) != noErr) {
            queue_ = nullptr;
            return;
        }
        for (int i = 0; i < kBuffers; ++i) {
            if (AudioQueueAllocateBuffer(queue_, kFrames * 4, &buffers_[i]) != noErr) {
                AudioQueueDispose(queue_, true);
                queue_ = nullptr;
                return;
            }
            buffers_[i]->mAudioDataByteSize = kFrames * 4;
            fill(this, queue_, buffers_[i]);  // the first buffers are filled before the queue starts
        }
        if (AudioQueueStart(queue_, nullptr) != noErr) {
            AudioQueueDispose(queue_, true);
            queue_ = nullptr;
        }
    }

    bool valid() const { return queue_ != nullptr; }

    ~CoreAudioOutput() override {
        if (queue_) AudioQueueDispose(queue_, true);  // stops the queue and waits for the callback to finish
    }

private:
    static constexpr int kBuffers = 4;

    // Called by Core Audio on its own thread whenever a buffer has played: fill it and send it back.
    static void fill(void* user, AudioQueueRef queue, AudioQueueBufferRef buffer) {
        auto* self = static_cast<CoreAudioOutput*>(user);
        self->render_(static_cast<int16_t*>(buffer->mAudioData), kFrames);
        AudioQueueEnqueueBuffer(queue, buffer, 0, nullptr);
    }

    RenderFn render_;
    AudioQueueRef queue_ = nullptr;
    AudioQueueBufferRef buffers_[kBuffers] = {};
};

std::unique_ptr<AudioOutput> openPlatformOutput(RenderFn render) {
    auto out = std::make_unique<CoreAudioOutput>(std::move(render));
    if (!out->valid()) return nullptr;
    return out;
}

#elif defined(PV_PS4)

// Plays through the PS4's main audio port. It only takes 48000 Hz, so the game's sound is stretched to that rate on
// the way out, by drawing straight lines between its samples.
class Ps4Output : public AudioOutput {
public:
    explicit Ps4Output(RenderFn render) : render_(std::move(render)) {
        sceUserServiceInitialize(nullptr);
        if (sceAudioOutInit() != 0) return;
        port_ = sceAudioOutOpen(ORBIS_USER_SERVICE_USER_ID_SYSTEM, ORBIS_AUDIO_OUT_PORT_TYPE_MAIN, 0, kOutFrames,
                                kOutRate, ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
        if (port_ <= 0) return;
        running_ = true;
        thread_ = std::thread([this] { run(); });
    }

    ~Ps4Output() override {
        running_ = false;
        if (thread_.joinable()) thread_.join();
        if (port_ > 0) sceAudioOutClose(port_);
    }

    bool valid() const { return port_ > 0; }

private:
    static constexpr int kOutRate = 48000;
    static constexpr int kOutFrames = 256;  // about 5 ms per output

    void run() {
        std::vector<int16_t> in;  // the game's stereo frames, at kRate
        std::vector<int16_t> out(kOutFrames * 2);
        double pos = 0;           // where the next output frame falls in `in`, in frames
        const double step = static_cast<double>(kRate) / kOutRate;
        while (running_) {
            for (int i = 0; i < kOutFrames; ++i) {
                // Frames floor(pos) and the one after it are needed. Drop what's behind, and ask for more.
                while (pos + 1 >= static_cast<double>(in.size() / 2)) {
                    const size_t drop = static_cast<size_t>(pos);
                    in.erase(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(drop * 2));
                    pos -= static_cast<double>(drop);
                    const size_t old = in.size();
                    in.resize(old + kFrames * 2);
                    render_(in.data() + old, kFrames);
                }
                const size_t f = static_cast<size_t>(pos);
                const double t = pos - static_cast<double>(f);
                for (int c = 0; c < 2; ++c) {
                    const double a = in[f * 2 + c];
                    const double b = in[(f + 1) * 2 + c];
                    out[i * 2 + c] = static_cast<int16_t>(a + (b - a) * t);
                }
                pos += step;
            }
            sceAudioOutOutput(port_, out.data());  // waits until the port wants more
        }
    }

    RenderFn render_;
    int32_t port_ = -1;
    std::atomic<bool> running_{false};
    std::thread thread_;
};

std::unique_ptr<AudioOutput> openPlatformOutput(RenderFn render) {
    auto out = std::make_unique<Ps4Output>(std::move(render));
    if (!out->valid()) return nullptr;
    return out;
}

#elif defined(__ANDROID__)

// Plays through AAudio, which is part of Android 8 and later.
class AndroidOutput : public AudioOutput {
public:
    explicit AndroidOutput(RenderFn render) : render_(std::move(render)) {
        if (!open()) return;
        valid_ = true;
        thread_ = std::thread([this] { run(); });
    }

    ~AndroidOutput() override {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
        close();
    }

    bool valid() const { return valid_; }

private:
    bool open() {
        AAudioStreamBuilder* builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) return false;
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setSampleRate(builder, kRate);
        const bool opened = AAudioStreamBuilder_openStream(builder, &stream_) == AAUDIO_OK;
        AAudioStreamBuilder_delete(builder);
        if (!opened) {
            stream_ = nullptr;
            return false;
        }
        AAudioStream_requestStart(stream_);
        return true;
    }

    void close() {
        if (stream_) AAudioStream_close(stream_);
        stream_ = nullptr;
    }

    void run() {
        std::vector<int16_t> buffer(2 * kFrames);
        while (!stop_) {
            // In the background the stream is closed, so the phone can rest. A stream also ends when headphones are
            // plugged in or out, and is then opened again for the new output.
            if (androidInBackground()) close();
            if (!stream_ && (androidInBackground() || !open())) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
            render_(buffer.data(), kFrames);
            for (int done = 0; done < kFrames && !stop_;) {
                const auto n = AAudioStream_write(stream_, buffer.data() + 2 * done, kFrames - done, 100000000);
                if (n < 0) {
                    close();
                    break;
                }
                done += n;
            }
        }
    }

    RenderFn render_;
    AAudioStream* stream_ = nullptr;
    bool valid_ = false;
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

std::unique_ptr<AudioOutput> openPlatformOutput(RenderFn render) {
    auto out = std::make_unique<AndroidOutput>(std::move(render));
    if (!out->valid()) return nullptr;
    return out;
}

#else

std::unique_ptr<AudioOutput> openPlatformOutput(RenderFn) {
    return nullptr;
}

#endif

}  // namespace

std::unique_ptr<AudioOutput> openAudioOutput(RenderFn render) {
    return openPlatformOutput(std::move(render));
}

}  // namespace pv
