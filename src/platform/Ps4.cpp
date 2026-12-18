#include "platform/Platform.h"

#ifdef PV_PS4

// The PS4, through the OpenOrbis toolchain: the screen (VideoOut) and the controller (in Gamepad.cpp).
// Experimental. It runs on consoles with homebrew enabled, such as with GoldHEN.

#include <orbis/UserService.h>
#include <orbis/VideoOut.h>
#include <orbis/libkernel.h>

#include <cstring>
#include <vector>

#include "platform/Gamepad.h"

namespace pv {

namespace {

// The game draws at half of 1080p, and each of its pixels becomes 2x2 on screen. That is the same picture as drawing at
// full size, since the art is scaled by whole numbers anyway, for a quarter of the work. The PS4's processor is much
// slower than a PC's.
constexpr int kOutW = 1920;
constexpr int kOutH = 1080;
constexpr int kDrawW = kOutW / 2;
constexpr int kDrawH = kOutH / 2;

constexpr int kBuffers = 2;
constexpr size_t kAlignment = 0x200000;           // direct memory comes in 2 MB pieces
constexpr uint32_t kPixelFormat = 0x80000000u;         // A8R8G8B8 sRGB: the canvas's own 0xAARRGGBB
constexpr int kTilingLinear = 1;
constexpr int kMemoryWriteCombined = 3;           // fast to write in order, slow to read back
constexpr int kMapReadWrite = 0x33;               // CPU and GPU may read and write

class Ps4Platform : public Platform {
public:
    Ps4Platform() {
        // Audio and the controller need the user service too. Calling this twice is harmless.
        sceUserServiceInitialize(nullptr);

        video_ = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, nullptr);
        if (video_ < 0) return;
        if (sceKernelCreateEqueue(&flipQueue_, "catengine flip") < 0) return;
        sceVideoOutAddFlipEvent(flipQueue_, video_, nullptr);

        const size_t frameBytes = static_cast<size_t>(kOutW) * kOutH * 4;
        const size_t total = (frameBytes * kBuffers + kAlignment - 1) / kAlignment * kAlignment;
        off_t offset = 0;
        if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), total, kAlignment, kMemoryWriteCombined,
                                          &offset) < 0) {
            return;
        }
        void* memory = nullptr;
        if (sceKernelMapDirectMemory(&memory, total, kMapReadWrite, 0, offset, kAlignment) < 0) return;
        for (int i = 0; i < kBuffers; ++i) {
            buffers_[i] = reinterpret_cast<uint32_t*>(static_cast<char*>(memory) + frameBytes * i);
            std::memset(buffers_[i], 0, frameBytes);
        }

        OrbisVideoOutBufferAttribute attribute{};
        sceVideoOutSetBufferAttribute(&attribute, kPixelFormat, kTilingLinear, 0, kOutW, kOutH, kOutW);
        if (sceVideoOutRegisterBuffers(video_, 0, reinterpret_cast<void* const*>(buffers_), kBuffers, &attribute) != 0) {
            return;
        }
        sceVideoOutSetFlipRate(video_, 0);  // 60 pictures a second
        valid_ = true;
    }

    ~Ps4Platform() override {
        if (video_ >= 0) sceVideoOutClose(video_);
    }

    bool valid() const { return valid_; }

    // The game runs until the player closes it from the PS4's own menu, which ends the program.
    bool poll(Input& input) override {
        gamepad_.poll(input);
        return true;
    }

    void present(const Canvas& canvas) override {
        if (canvas.width() != kDrawW || canvas.height() != kDrawH) return;
        // The buffer drawn now was on screen until the last picture replaced it, so wait for that to happen.
        waitForFlip(flipId_);
        uint32_t* out = buffers_[current_];
        const uint32_t* in = canvas.pixels().data();
        // Each row is doubled into `row` first, then copied twice: the screen's memory is slow to read back.
        for (int y = 0; y < kDrawH; ++y) {
            const uint32_t* src = in + static_cast<size_t>(y) * kDrawW;
            for (int x = 0; x < kDrawW; ++x) row_[2 * x] = row_[2 * x + 1] = src[x] | 0xFF000000u;
            std::memcpy(out + static_cast<size_t>(2 * y) * kOutW, row_.data(), kOutW * 4);
            std::memcpy(out + static_cast<size_t>(2 * y + 1) * kOutW, row_.data(), kOutW * 4);
        }
        sceVideoOutSubmitFlip(video_, current_, ORBIS_VIDEO_OUT_FLIP_VSYNC, ++flipId_);
        current_ = (current_ + 1) % kBuffers;
    }

    void windowSize(int& w, int& h) const override {
        w = kDrawW;
        h = kDrawH;
    }

private:
    // Waits until the picture sent with `id` is on screen. Nothing was sent yet when `id` is 0.
    void waitForFlip(int64_t id) {
        if (id == 0) return;
        for (;;) {
            OrbisVideoOutFlipStatus status{};
            sceVideoOutGetFlipStatus(video_, &status);
            if (status.flipArg >= id) return;
            OrbisKernelEvent event{};
            int count = 0;
            if (sceKernelWaitEqueue(flipQueue_, &event, 1, &count, nullptr) != 0) return;
        }
    }

    int video_ = -1;
    OrbisKernelEqueue flipQueue_{};
    uint32_t* buffers_[kBuffers] = {};
    int current_ = 0;
    int64_t flipId_ = 0;
    bool valid_ = false;
    std::vector<uint32_t> row_ = std::vector<uint32_t>(kOutW);
    Gamepad gamepad_;
};

}  // namespace

std::unique_ptr<Platform> createPs4Platform() {
    auto platform = std::make_unique<Ps4Platform>();
    if (!platform->valid()) return nullptr;
    return platform;
}

}  // namespace pv

#else

namespace pv {

std::unique_ptr<Platform> createPs4Platform() {
    return nullptr;
}

}  // namespace pv

#endif
