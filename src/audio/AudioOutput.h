#pragma once

#include <cstdint>
#include <functional>
#include <memory>

namespace pv {

// Fills `out` with interleaved stereo 16-bit frames: 2 * frames samples.
using RenderFn = std::function<void(int16_t* out, int frames)>;

// An open audio device that keeps asking for sound and playing it.
class AudioOutput {
public:
    virtual ~AudioOutput() = default;
};

// Opens the system's audio output and plays whatever `render` produces. Returns nullptr when
// there is no audio device, or this build has no audio support; the game then runs silently.
std::unique_ptr<AudioOutput> openAudioOutput(RenderFn render);

}  // namespace pv
