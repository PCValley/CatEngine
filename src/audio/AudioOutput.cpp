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
