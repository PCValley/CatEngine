#include "platform/Gamepad.h"

#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#include <xinput.h>
#endif

#ifdef PV_PS4
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <linux/joystick.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#endif

namespace pv {

namespace {

// Stick and D-pad values run from -32767 to 32767. Smaller movements count as centred.
constexpr int kDeadzone = 12000;

// Axis numbers on a standard pad: 0 and 1 are the left stick, 6 and 7 are the D-pad.
constexpr int kAxisX1 = 0;
constexpr int kAxisY1 = 1;
constexpr int kHatX = 6;
constexpr int kHatY = 7;

#ifndef __APPLE__
// Retry opening the controller about every two seconds (poll runs at 60 Hz).
constexpr int kRetryFrames = 120;
#endif

}  // namespace

Gamepad::~Gamepad() {
    close();
}

void Gamepad::open() {
#if defined(__linux__) && !defined(__ANDROID__)
    // PCVALLEY_JOYSTICK overrides the device, which is handy for testing without a controller.
    const char* path = std::getenv("PCVALLEY_JOYSTICK");
    fd_ = ::open(path ? path : "/dev/input/js0", O_RDONLY | O_NONBLOCK);
    if (fd_ < 0) return;

    // The controller's name tells us which glyphs to draw. Sony pads are PlayStation layout.
    char name[128] = {};
    style_ = "xbox";
    if (ioctl(fd_, JSIOCGNAME(sizeof name), name) >= 0) {
        std::string n(name);
        if (n.find("Sony") != std::string::npos || n.find("PLAYSTATION") != std::string::npos ||
            n.find("DualShock") != std::string::npos || n.find("DualSense") != std::string::npos) {
            style_ = "playstation";
        }
    }

    // Each joystick button number maps to a kernel button code. Turn those codes into button names.
    __u16 codes[KEY_MAX - BTN_MISC + 1] = {};
    keys_.assign(256, nullptr);
    if (ioctl(fd_, JSIOCGBTNMAP, codes) >= 0) {
        for (size_t i = 0; i < keys_.size(); ++i) {
            switch (codes[i]) {
                case BTN_A: keys_[i] = "a"; break;
                case BTN_B: keys_[i] = "b"; break;
                case BTN_X: keys_[i] = "x"; break;
                case BTN_Y: keys_[i] = "y"; break;
                case BTN_TL: keys_[i] = "lb"; break;
                case BTN_TR: keys_[i] = "rb"; break;
                case BTN_START: keys_[i] = "start"; break;
                case BTN_SELECT: keys_[i] = "select"; break;
                default: break;
            }
        }
    }
#endif
}

void Gamepad::close() {
#if defined(__linux__) && !defined(__ANDROID__)
    if (fd_ >= 0) ::close(fd_);
#elif defined(PV_PS4)
    if (fd_ >= 0) scePadClose(fd_);
#endif
    fd_ = -1;
    keys_.clear();
    for (auto& v : axes_) v = 0;
}

void Gamepad::setKey(const char* key, bool down, Input& input) {
    // Gamepad names skip the keyboard bindings, so a rebound key never changes what a button does.
    const std::string name = std::string("pad:") + key;
    if (down) {
        // A key that was already held is not pressed again.
        if (input.down.insert(name).second) {
            input.pressed.insert(name);
            input.padPressed = true;
        }
    } else {
        input.down.erase(name);
    }
}

void Gamepad::poll(Input& input) {
    input.padPressed = false;
#if defined(__linux__) && !defined(__ANDROID__)
    if (fd_ < 0) {
        if (retryCountdown_ > 0) {
            --retryCountdown_;
            return;
        }
        open();
        retryCountdown_ = kRetryFrames;
        if (fd_ < 0) return;
    }
    input.padStyle = style_;

    js_event ev{};
    ssize_t n;
    while ((n = ::read(fd_, &ev, sizeof ev)) == static_cast<ssize_t>(sizeof ev)) {
        // The initial state of each control arrives marked INIT. It isn't a press, so skip it.
        if (ev.type & JS_EVENT_INIT) continue;
        if (ev.type & JS_EVENT_BUTTON) {
            button(ev.number, ev.value != 0, input);
        } else if (ev.type & JS_EVENT_AXIS) {
            axis(ev.number, ev.value, input);
        }
    }
    // Zero bytes or a real error means the controller was unplugged.
    if (n == 0 || (n < 0 && errno != EAGAIN)) {
        setKey("left", false, input);
        setKey("right", false, input);
        setKey("up", false, input);
        setKey("down", false, input);
        input.padStyle.clear();
        close();
    }
#elif defined(_WIN32)
    pollXInput(input);
#elif defined(__APPLE__)
    pollGameController(input);
#elif defined(PV_PS4)
    pollPs4(input);
#else
    (void)input;
#endif
}

#if defined(_WIN32) || defined(__APPLE__) || defined(PV_PS4)
void Gamepad::setHeld(const std::vector<std::string>& now, Input& input) {
    for (const std::string& key : now) {
        if (std::find(held_.begin(), held_.end(), key) == held_.end()) setKey(key.c_str(), true, input);
    }
    for (const std::string& key : held_) {
        if (std::find(now.begin(), now.end(), key) == now.end()) setKey(key.c_str(), false, input);
    }
    held_ = now;
}
#endif

#ifdef _WIN32
void Gamepad::pollXInput(Input& input) {
    if (xinputSlot_ < 0) {
        // Looking for a controller is slow, so it's done only every couple of seconds.
        if (retryCountdown_ > 0) {
            --retryCountdown_;
            return;
        }
        retryCountdown_ = kRetryFrames;
        for (DWORD slot = 0; slot < XUSER_MAX_COUNT; ++slot) {
            XINPUT_STATE probe{};
            if (XInputGetState(slot, &probe) == ERROR_SUCCESS) {
                xinputSlot_ = static_cast<int>(slot);
                break;
            }
        }
        if (xinputSlot_ < 0) return;
    }
    input.padStyle = "xbox";

    XINPUT_STATE state{};
    if (XInputGetState(static_cast<DWORD>(xinputSlot_), &state) != ERROR_SUCCESS) {
        // Unplugged: let go of everything it was holding, and look for a controller again.
        xinputSlot_ = -1;
        retryCountdown_ = kRetryFrames;
        input.padStyle.clear();
        setHeld({}, input);
        return;
    }

    const XINPUT_GAMEPAD& pad = state.Gamepad;
    const WORD b = pad.wButtons;
    std::vector<std::string> now;
    if (b & XINPUT_GAMEPAD_A) now.push_back("a");
    if (b & XINPUT_GAMEPAD_B) now.push_back("b");
    if (b & XINPUT_GAMEPAD_X) now.push_back("x");
    if (b & XINPUT_GAMEPAD_Y) now.push_back("y");
    if (b & XINPUT_GAMEPAD_LEFT_SHOULDER) now.push_back("lb");
    if (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) now.push_back("rb");
    if (b & XINPUT_GAMEPAD_START) now.push_back("start");
    if (b & XINPUT_GAMEPAD_BACK) now.push_back("select");
    // The left stick and the D-pad both drive the four directions. The stick's up is positive.
    if (pad.sThumbLX < -kDeadzone || (b & XINPUT_GAMEPAD_DPAD_LEFT)) now.push_back("left");
    if (pad.sThumbLX > kDeadzone || (b & XINPUT_GAMEPAD_DPAD_RIGHT)) now.push_back("right");
    if (pad.sThumbLY > kDeadzone || (b & XINPUT_GAMEPAD_DPAD_UP)) now.push_back("up");
    if (pad.sThumbLY < -kDeadzone || (b & XINPUT_GAMEPAD_DPAD_DOWN)) now.push_back("down");

    setHeld(now, input);
}
#endif

#ifdef PV_PS4
// The controller of the user who started the game. fd_ holds its handle.
void Gamepad::pollPs4(Input& input) {
    input.padStyle = "playstation";
    if (fd_ < 0) {
        if (retryCountdown_ > 0) {
            --retryCountdown_;
            return;
        }
        retryCountdown_ = kRetryFrames;
        static const bool ready = scePadInit() == 0;
        int32_t user = -1;
        if (!ready || sceUserServiceGetInitialUser(&user) != 0) return;
        fd_ = scePadOpen(user, 0, 0, nullptr);
        if (fd_ < 0) return;
    }

    OrbisPadData pad{};
    if (scePadReadState(fd_, &pad) != 0 || !pad.connected) {
        // Switched off or out of range: let go of everything. The handle stays, and works again once it's back. The
        // hints keep PlayStation buttons, since there is no other way to play.
        setHeld({}, input);
        return;
    }

    // Sticks run from 0 to 255 with 128 in the middle, and down is larger. Small movements count as centred.
    constexpr int kStickDeadzone = 48;
    const int x = pad.leftStick.x - 128;
    const int y = pad.leftStick.y - 128;
    const uint32_t b = pad.buttons;
    std::vector<std::string> now;
    if (b & ORBIS_PAD_BUTTON_CROSS) now.push_back("a");
    if (b & ORBIS_PAD_BUTTON_CIRCLE) now.push_back("b");
    if (b & ORBIS_PAD_BUTTON_SQUARE) now.push_back("x");
    if (b & ORBIS_PAD_BUTTON_TRIANGLE) now.push_back("y");
    if (b & ORBIS_PAD_BUTTON_L1) now.push_back("lb");
    if (b & ORBIS_PAD_BUTTON_R1) now.push_back("rb");
    if (b & ORBIS_PAD_BUTTON_OPTIONS) now.push_back("start");
    if (b & ORBIS_PAD_BUTTON_TOUCH_PAD) now.push_back("select");
    if (x < -kStickDeadzone || (b & ORBIS_PAD_BUTTON_LEFT)) now.push_back("left");
    if (x > kStickDeadzone || (b & ORBIS_PAD_BUTTON_RIGHT)) now.push_back("right");
    if (y < -kStickDeadzone || (b & ORBIS_PAD_BUTTON_UP)) now.push_back("up");
    if (y > kStickDeadzone || (b & ORBIS_PAD_BUTTON_DOWN)) now.push_back("down");

    setHeld(now, input);
}
#endif

void Gamepad::button(int number, bool down, Input& input) {
    if (number < 0 || number >= static_cast<int>(keys_.size())) return;
    if (keys_[number] != nullptr) setKey(keys_[number], down, input);
}

void Gamepad::axis(int number, int value, Input& input) {
    if (number < 0 || number >= 8) return;
    axes_[number] = static_cast<int16_t>(value);
    updateDirections(input);
}

// The stick and the D-pad both drive the four directions. Either one can hold a direction.
void Gamepad::updateDirections(Input& input) {
    bool left = axes_[kAxisX1] < -kDeadzone || axes_[kHatX] < -kDeadzone;
    bool right = axes_[kAxisX1] > kDeadzone || axes_[kHatX] > kDeadzone;
    bool up = axes_[kAxisY1] < -kDeadzone || axes_[kHatY] < -kDeadzone;
    bool down = axes_[kAxisY1] > kDeadzone || axes_[kHatY] > kDeadzone;
    setKey("left", left, input);
    setKey("right", right, input);
    setKey("up", up, input);
    setKey("down", down, input);
}

}  // namespace pv
