#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "render/Canvas.h"

namespace pv {

class Art;

// A finger on the screen, in pixels of the drawing area.
struct Finger {
    int id = 0;
    int x = 0;
    int y = 0;
};

// Parts of the screen, at each side, that a camera or a rounded corner covers.
struct SafeEdges {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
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

}  // namespace pv
