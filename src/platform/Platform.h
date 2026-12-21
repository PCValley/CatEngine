#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_set>

#include "render/Canvas.h"

namespace pv {

class Art;

// The mouse. Positions are in pixels of the drawing area, the same units as SCREEN_W and SCREEN_H.
// Buttons are "left", "middle" and "right".
struct Mouse {
    int x = 0;
    int y = 0;
    bool inside = false;                          // the pointer is over the window
    double wheel = 0;                             // notches turned since the last game update, up is positive
    std::unordered_set<std::string> down;         // held right now
    std::unordered_set<std::string> pressed;      // went down since the last game update
    std::unordered_set<std::string> released;     // went up since the last game update
    // Set once the game has asked for the mouse. Wayland only listens to it from then on, because a program that
    // listens has to draw the pointer itself.
    bool wanted = false;

    void press(const std::string& button) {
        if (down.insert(button).second) pressed.insert(button);
    }
    void release(const std::string& button) {
        if (down.erase(button) > 0) released.insert(button);
    }
    // Forgets what happened since the last update, once an update has seen it.
    void clearChanges() {
        wheel = 0;
        pressed.clear();
        released.clear();
    }
};

// Parts of the screen, at each side, that a camera or a rounded corner covers.
struct SafeEdges {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
};

// A touchscreen. The game chooses what fingers do: hold the buttons of an on-screen gamepad, or touch the game itself.
// Then one finger is the mouse's left button, and another can steer a joystick (see TouchScreen in Touch.h).
struct Touch {
    bool active = false;             // the player's last input was a finger
    bool screen = false;             // set by the game: fingers touch the game, and there is no on-screen gamepad
    bool stick = false;              // set by the game: a finger landing on the joystick steers it
    double stickX = 0, stickY = 0;   // -1 to 1 each, and never longer than 1 together
    SafeEdges safe;
};

// Key names are lowercase: "a".."z", "0".."9", "up", "down", "left", "right",
// "space", "tab", "esc", "enter", "f5", "f6", "f11".
// Scripts see the logical view: `down` and `pressed` hold action names ("e", "esc", "up", ...), which the
// engine maps from the physical keys in `binds`. The platform fills the raw view, where names are physical
// keys, and gamepad buttons are prefixed with "pad:".
//
// Gamepad buttons are named by their place, as on an Xbox pad: "a" (bottom), "b" (right), "x" (left), "y" (top),
// "lb", "rb", "start" and "select". On a PlayStation pad those are Cross, Circle, Square, Triangle, L1, R1, Options and
// the touchpad. `padBinds` maps actions to them. The stick and the D-pad always give "pad:up" and the other directions.
struct Input {
    std::unordered_set<std::string> down;     // held right now
    std::unordered_set<std::string> pressed;  // went down since the last game update
    // Action name -> the physical key that triggers it. Every action starts on its own name.
    std::map<std::string, std::string> binds = {
        {"up", "up"},   {"down", "down"}, {"left", "left"},   {"right", "right"}, {"e", "e"},
        {"esc", "esc"}, {"f5", "f5"},     {"q", "q"},         {"r", "r"},     {"l", "l"},
    };
    // Action -> the gamepad button that triggers it, or "" for none.
    std::map<std::string, std::string> padBinds = {
        {"e", "a"}, {"esc", "b"}, {"r", "x"}, {"f5", "y"}, {"q", "lb"}, {"l", "start"},
    };
    // A gamepad direction held down presses again, so lists scroll: first after repeatDelay game updates, then every
    // repeatEvery updates. The default is 0.4 seconds, then 12 times a second. A delay of 0 turns it off.
    int repeatDelay = 24;
    int repeatEvery = 5;
    bool padPressed = false;   // a gamepad button or direction went down during the last poll
    bool lastPad = false;      // the most recent input came from a gamepad, so hints show its glyphs
    bool tapped = false;       // a finger touched the screen, anywhere; it skips the start-up logos
    std::string padStyle;      // "xbox" or "playstation" for the connected gamepad, empty if none
    Mouse mouse;
    Touch touch;
};

class Platform {
public:
    virtual ~Platform() = default;

    // Processes pending events and updates `input`. Returns false when the program should exit.
    virtual bool poll(Input& input) = 0;
    // Shows the framebuffer.
    virtual void present(const Canvas& canvas) = 0;
    // True when every poll is exactly one game step (for reproducible headless runs).
    virtual bool fixedStep() const { return false; }
    // Switches the window between windowed and fullscreen. No-op where that makes no sense.
    virtual void toggleFullscreen() {}
    // Hides the system's pointer over the window, for a game that has its own. Call it before the first poll.
    virtual void hidePointer() {}
    // The window's icon, for the taskbar. Only X11 takes it from the running program. Wayland desktops read it from the
    // game's .desktop file, and Windows and macOS from the program itself.
    virtual void setIcon(const Sprite& icon) { (void)icon; }
    // Draws controls over the finished picture, such as a phone's on-screen buttons.
    virtual void drawControls(Canvas& canvas, const Art& art) { (void)canvas, (void)art; }
    // Called from poll when the player leaves the app, before the game stops. The system may never let it go on.
    std::function<void()> onLeave;
    // Current size of the drawing area in pixels. The framebuffer is always this size.
    virtual void windowSize(int& w, int& h) const = 0;
};

// Real window of windowW x windowH pixels. Returns nullptr if no display is available.
std::unique_ptr<Platform> createX11Platform(int windowW, int windowH, bool fullscreen, const std::string& title);

// Windows window. Returns nullptr if the build isn't for Windows or the window can't be made.
std::unique_ptr<Platform> createWin32Platform(int windowW, int windowH, bool fullscreen, const std::string& title);

// macOS window (Cocoa). Returns nullptr if the build isn't for macOS or the window can't be made.
std::unique_ptr<Platform> createCocoaPlatform(int windowW, int windowH, bool fullscreen, const std::string& title);

// The PS4's screen and controller (OpenOrbis). Returns nullptr if the build isn't for the PS4 or the screen can't be
// opened.
std::unique_ptr<Platform> createPs4Platform();

// The Android app's screen, controllers and keyboards. Returns nullptr if the build isn't for Android.
std::unique_ptr<Platform> createAndroidPlatform();

// Wayland window. Returns nullptr if Wayland isn't available (not built in, or no display).
std::unique_ptr<Platform> createWaylandPlatform(int windowW, int windowH, bool fullscreen, const std::string& title);

// The window for this session. `backend` is "auto", "x11" or "wayland". Auto uses Wayland when
// a Wayland display can be reached, and X11 otherwise. A forced backend that can't open falls back
// to the other one.
std::unique_ptr<Platform> createWindowPlatform(int windowW, int windowH, bool fullscreen, const std::string& title,
                                               const std::string& backend);

// Offscreen run for tests and screenshots. `keys` is a schedule such as "right*60,e*1":
// each entry holds a key for N frames (N defaults to 1). `mouse` is a second schedule that runs beside it, such as
// "100:80*5,100:80+left*2,100:80+wheel-1": a position, then any buttons held there and notches of the wheel.
// With `touch`, the left button is a finger instead, and "+finger30:200" is a second one.
// Throws std::invalid_argument if `mouse` can't be read.
std::unique_ptr<Platform> createHeadlessPlatform(int width, int height, int frames, const std::string& keys,
                                                 const std::string& mouse = "", bool touch = false);

}  // namespace pv
