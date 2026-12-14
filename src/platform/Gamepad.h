#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "platform/Platform.h"

namespace pv {

// Reads a gamepad and turns it into the same key names the keyboard produces, so the
// game needs no controller code. Linux uses the kernel joystick interface (/dev/input/js0).
// Windows uses XInput, which reports Xbox-style controllers (and PlayStation pads that the
// system maps to XInput). Those are always drawn with Xbox glyphs. macOS uses its Game Controller framework.
//
//   left stick or D-pad  -> up, down, left, right
//   A                    -> e          (confirm, talk, interact)
//   B, Start             -> esc        (back, menu)
//   X                    -> r          (turn a piece while decorating)
//   Y                    -> f5         (save)
//   LB                   -> q          (turn a piece the other way)
//
// Buttons are matched by the kernel's name for them (A, B, X, Y, LB, Start), not by their
// number, so a controller whose buttons come in a different order still works.
class Gamepad {
public:
    ~Gamepad();

    // Reads whatever events are waiting and updates `input`. Never blocks.
    void poll(Input& input);

private:
    void open();
    void close();
    void button(int number, bool down, Input& input);
    void axis(int number, int value, Input& input);
    void updateDirections(Input& input);
    static void setKey(const char* key, bool down, Input& input);
#if defined(_WIN32) || defined(__APPLE__)
    // These systems report what is held rather than events. This finds the presses and releases.
    void setHeld(const std::vector<std::string>& now, Input& input);
    std::vector<std::string> held_;     // game keys the controller held at the last poll
#endif
#ifdef _WIN32
    void pollXInput(Input& input);
    int xinputSlot_ = -1;               // the XInput controller in use (0 to 3), or -1
#endif
#ifdef __APPLE__
    void pollGameController(Input& input);  // in GamepadMac.mm
#else
    int retryCountdown_ = 0;
#endif

    int fd_ = -1;
    int16_t axes_[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    std::string style_;                // "xbox" or "playstation", from the controller's name
    std::vector<const char*> keys_;    // game key for each joystick button number, or nullptr
};

}  // namespace pv
