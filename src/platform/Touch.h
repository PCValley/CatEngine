#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "platform/Platform.h"
#include "render/Canvas.h"

namespace pv {

class Art;

// A finger on the screen, in pixels of the drawing area.
struct Finger {
    int id = 0;
    int x = 0;
    int y = 0;
};

// An on-screen gamepad: a D-pad on the left, and the buttons on the right. It holds the same buttons as a real one, so
// scripts and the player's button choices work as they are.
class TouchPad {
public:
    // Places the controls for a screen of this size. Cheap to call again when nothing changed.
    void layout(int width, int height, const SafeEdges& safe);
    // The fingers on the screen now. A finger keeps the control it landed on until it is lifted, but can slide around
    // the D-pad.
    void update(const std::vector<Finger>& fingers);
    // The buttons held, by their place on a gamepad: "a", "up" and so on.
    const std::set<std::string>& held() const { return held_; }
    void draw(Canvas& canvas, const Art& art, const std::string& padStyle) const;

private:
    struct Button {
        const char* name;
        int x, y;    // the middle
        int radius;  // what is drawn; a finger may miss by a little
        int glyph;   // how many times bigger the button's picture is drawn
    };

    std::string find(const Finger& finger) const;
    void steer(const Finger& finger);

    int zoom_ = 0;
    int width_ = 0;
    int height_ = 0;
    SafeEdges safe_;
    int padX_ = 0, padY_ = 0, padRadius_ = 0;
    std::vector<Button> buttons_;
    std::map<int, std::string> owned_;  // finger -> the control it landed on: a button's name, "dpad", or "" for none
    std::set<std::string> held_;
};

// What the fingers do, as the game asked for in Input::touch: they hold the on-screen gamepad, or they steer a joystick
// and act as the mouse. The joystick stays in the bottom left corner. A finger that landed on it, or close by, can
// slide anywhere and still steers.
class TouchScreen {
public:
    void layout(int width, int height, const SafeEdges& safe);
    // The fingers on the screen now. Call it after every change, and once per poll so a new choice of the game is seen.
    void update(const std::vector<Finger>& fingers, Input& input);
    void refresh(Input& input) { update(std::vector<Finger>(fingers_), input); }
    // Forgets the fingers without counting them as lifted, such as when the player leaves the app.
    void cancel(Input& input);
    const std::set<std::string>& held() const { return pad_.held(); }
    void draw(Canvas& canvas, const Art& art, const std::string& padStyle) const;

private:
    void steer(const Finger& finger, Touch& touch);

    TouchPad pad_;
    int width_ = 0, height_ = 0, zoom_ = 1;
    SafeEdges safe_;
    std::vector<Finger> fingers_;
    std::set<int> ignored_;  // fingers that were down when the game changed what they do; they count again once lifted
    int stickFinger_ = -1;
    int mouseFinger_ = -1;
    int baseX_ = 0, baseY_ = 0;  // the middle of the joystick
    int knobX_ = 0, knobY_ = 0;
    bool screen_ = false;
    bool stick_ = false;
};

}  // namespace pv
