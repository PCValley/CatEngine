#include "platform/Touch.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "render/Art.h"

namespace pv {

namespace {

// Sizes are in the design's units (the screen is at least 480x270 of them). On a phone one is about 0.2 mm.
constexpr int kMargin = 12;
constexpr int kBottomBar = 26;   // games often have a line of text along the bottom
constexpr int kDpadRadius = 44;
constexpr int kDpadArm = 15;     // half the width of an arm of the cross
constexpr int kDpadCentre = 9;   // a finger closer to the middle than this gives no direction
constexpr int kButtonRadius = 17;
constexpr int kButtonSpread = 29;  // from the middle of the four buttons to each of them
constexpr int kSmallRadius = 13;
constexpr int kMiss = 7;         // how far beside a control a finger may land

constexpr int kStickRadius = 34;
constexpr int kKnobRadius = 15;
constexpr int kStickMiss = 24;       // how far beside the joystick a finger may land
constexpr double kStickDead = 0.15;  // closer to the middle than this is standing still
constexpr double kStickFull = 0.75;  // full speed from here on

constexpr Color kBack = rgba(16, 18, 30, 105);
constexpr Color kBackHeld = rgba(255, 230, 150, 130);
constexpr Color kStickIdle = rgba(235, 235, 245, 90);
constexpr Color kMark = rgba(235, 235, 245, 170);
constexpr uint8_t kGlyphAlpha = 190;

int square(int v) { return v * v; }

// A circle in steps of `z` pixels, so it matches the pixel art.
void circle(Canvas& canvas, int cx, int cy, int radius, int z, Color c) {
    const int r = radius / z;
    for (int y = -r; y < r; ++y) {
        int half = 0;
        while (square(2 * half + 1) + square(2 * y + 1) <= square(2 * r)) ++half;
        if (half > 0) canvas.fillRect(cx - half * z, cy + y * z, 2 * half * z, z, c);
    }
}

}  // namespace

void TouchPad::layout(int width, int height, const SafeEdges& safe) {
    if (width == width_ && height == height_ && safe.left == safe_.left && safe.right == safe_.right &&
        safe.top == safe_.top && safe.bottom == safe_.bottom) {
        return;
    }
    width_ = width;
    height_ = height;
    safe_ = safe;
    zoom_ = std::max(1, std::min(width / 480, height / 270));
    const int z = zoom_;
    const int left = safe.left + kMargin * z;
    const int right = width - safe.right - kMargin * z;
    const int bottom = height - std::max(safe.bottom, kBottomBar * z) - 6 * z;

    padRadius_ = kDpadRadius * z;
    padX_ = left + padRadius_;
    padY_ = bottom - padRadius_;

    // The four buttons sit as on a real gamepad: A at the bottom, B on the right, X on the left and Y on top.
    const int reach = (kButtonSpread + kButtonRadius) * z;
    const int cx = right - reach;
    const int cy = bottom - reach;
    const int spread = kButtonSpread * z;
    const int small = kSmallRadius * z;
    const int top = cy - reach - 8 * z - small;
    buttons_ = {
        {"a", cx, cy + spread, kButtonRadius * z, 2 * z},
        {"b", cx + spread, cy, kButtonRadius * z, 2 * z},
        {"x", cx - spread, cy, kButtonRadius * z, 2 * z},
        {"y", cx, cy - spread, kButtonRadius * z, 2 * z},
        {"lb", cx - reach + small, top, small, z},
        {"start", cx + reach - small, top, small, z},
    };
    owned_.clear();
    held_.clear();
}

std::string TouchPad::find(const Finger& f) const {
    const int miss = kMiss * zoom_;
    if (square(f.x - padX_) + square(f.y - padY_) <= square(padRadius_ + miss)) return "dpad";
    // The nearest button, when the finger is close to more than one.
    std::string best;
    int bestDistance = 0;
    for (const Button& b : buttons_) {
        const int d = square(f.x - b.x) + square(f.y - b.y);
        if (d > square(b.radius + miss)) continue;
        if (best.empty() || d < bestDistance) {
            best = b.name;
            bestDistance = d;
        }
    }
    return best;
}

// Eight directions. The straight ones are wider than the diagonals, because menus only use those.
void TouchPad::steer(const Finger& f) {
    const int dx = f.x - padX_;
    const int dy = f.y - padY_;
    const int ax = std::abs(dx);
    const int ay = std::abs(dy);
    if (square(dx) + square(dy) < square(kDpadCentre * zoom_)) return;
    if (2 * ax > ay) held_.insert(dx < 0 ? "left" : "right");
    if (2 * ay > ax) held_.insert(dy < 0 ? "up" : "down");
}

void TouchPad::update(const std::vector<Finger>& fingers) {
    std::map<int, std::string> now;
    held_.clear();
    for (const Finger& f : fingers) {
        const auto old = owned_.find(f.id);
        const std::string control = old != owned_.end() ? old->second : find(f);
        now[f.id] = control;
        if (control == "dpad") {
            steer(f);
        } else if (!control.empty()) {
            held_.insert(control);
        }
    }
    owned_ = std::move(now);
}

void TouchPad::draw(Canvas& canvas, const Art& art, const std::string& padStyle) const {
    if (zoom_ == 0) return;
    const int z = zoom_;
    // The cross: the arms, the middle, then a mark on each arm.
    const int arm = kDpadArm * z;
    const int length = padRadius_ - arm;
    auto back = [&](const char* name) { return held_.count(name) ? kBackHeld : kBack; };
    canvas.fillRect(padX_ - arm, padY_ - arm, 2 * arm, 2 * arm, kBack);
    canvas.fillRect(padX_ - arm, padY_ - padRadius_, 2 * arm, length, back("up"));
    canvas.fillRect(padX_ - arm, padY_ + arm, 2 * arm, length, back("down"));
    canvas.fillRect(padX_ - padRadius_, padY_ - arm, length, 2 * arm, back("left"));
    canvas.fillRect(padX_ + arm, padY_ - arm, length, 2 * arm, back("right"));
    const int tip = padRadius_ - 7 * z;
    for (int i = 0; i < 6; ++i) {
        const int half = (i + 1) * z;
        canvas.fillRect(padX_ - half, padY_ - tip + i * z, 2 * half, z, kMark);
        canvas.fillRect(padX_ - half, padY_ + tip - (i + 1) * z, 2 * half, z, kMark);
        canvas.fillRect(padX_ - tip + i * z, padY_ - half, z, 2 * half, kMark);
        canvas.fillRect(padX_ + tip - (i + 1) * z, padY_ - half, z, 2 * half, kMark);
    }

    const std::string prefix = padStyle == "playstation" ? "glyph_ps_" : "glyph_xbox_";
    for (const Button& b : buttons_) {
        circle(canvas, b.x, b.y, b.radius, z, back(b.name));
        const Sprite* found = art.find(prefix + b.name);
        if (!found) continue;
        Sprite glyph = *found;
        for (Color& c : glyph.pixels) {
            if (c >> 24) c = (c & 0x00FFFFFFu) | (static_cast<Color>(kGlyphAlpha) << 24);
        }
        canvas.blit(glyph, b.x - glyph.w * b.glyph / 2, b.y - glyph.h * b.glyph / 2, false, b.glyph);
    }
}

void TouchScreen::layout(int width, int height, const SafeEdges& safe) {
    pad_.layout(width, height, safe);
    width_ = width;
    height_ = height;
    safe_ = safe;
    zoom_ = std::max(1, std::min(width / 480, height / 270));
    baseX_ = safe.left + (kMargin + kStickRadius) * zoom_;
    baseY_ = height - std::max(safe.bottom, kBottomBar * zoom_) - (6 + kStickRadius) * zoom_;
}

void TouchScreen::update(const std::vector<Finger>& fingers, Input& input) {
    Touch& touch = input.touch;
    fingers_ = fingers;
    touch.safe = safe_;
    if (touch.screen != screen_) {
        for (const Finger& f : fingers) ignored_.insert(f.id);
        stickFinger_ = mouseFinger_ = -1;
        input.mouse.down.clear();
        screen_ = touch.screen;
    }
    stick_ = touch.screen && touch.stick;
    if (!stick_ && stickFinger_ >= 0) {
        ignored_.insert(stickFinger_);
        stickFinger_ = -1;
    }
    auto onScreen = [&](int id) {
        return std::any_of(fingers.begin(), fingers.end(), [&](const Finger& f) { return f.id == id; });
    };
    for (auto it = ignored_.begin(); it != ignored_.end();) it = onScreen(*it) ? std::next(it) : ignored_.erase(it);

    if (!screen_) {
        std::vector<Finger> counted;
        for (const Finger& f : fingers) {
            if (!ignored_.count(f.id)) counted.push_back(f);
        }
        pad_.update(counted);
        return;
    }
    pad_.update({});
    touch.stickX = touch.stickY = 0;
    if (!onScreen(stickFinger_)) stickFinger_ = -1;
    if (mouseFinger_ >= 0 && !onScreen(mouseFinger_)) {
        mouseFinger_ = -1;
        input.mouse.release("left");
        input.mouse.inside = false;
    }
    for (const Finger& f : fingers) {
        if (ignored_.count(f.id)) continue;
        if (stick_ && stickFinger_ < 0 && f.id != mouseFinger_ &&
            std::hypot(f.x - baseX_, f.y - baseY_) <= (kStickRadius + kStickMiss) * zoom_) {
            stickFinger_ = f.id;
        }
        if (f.id == stickFinger_) {
            steer(f, touch);
            continue;
        }
        const bool landed = mouseFinger_ < 0;
        if (landed) mouseFinger_ = f.id;
        if (f.id != mouseFinger_) {
            ignored_.insert(f.id);
            continue;
        }
        input.mouse.x = f.x;
        input.mouse.y = f.y;
        input.mouse.inside = true;
        if (landed) input.mouse.press("left");
    }
}

void TouchScreen::steer(const Finger& f, Touch& touch) {
    const double radius = kStickRadius * zoom_;
    const double dx = f.x - baseX_;
    const double dy = f.y - baseY_;
    const double length = std::hypot(dx, dy);
    // The knob stops at the edge, however far the finger slides.
    const double reach = length > radius ? radius / length : 1.0;
    knobX_ = baseX_ + static_cast<int>(dx * reach);
    knobY_ = baseY_ + static_cast<int>(dy * reach);
    if (length < kStickDead * radius) return;
    const double speed = std::min(1.0, (length / radius - kStickDead) / (kStickFull - kStickDead));
    touch.stickX = dx / length * speed;
    touch.stickY = dy / length * speed;
}

void TouchScreen::cancel(Input& input) {
    fingers_.clear();
    ignored_.clear();
    stickFinger_ = mouseFinger_ = -1;
    pad_.update({});
    input.mouse.down.clear();
    input.mouse.inside = false;
    input.touch.stickX = input.touch.stickY = 0;
}

void TouchScreen::draw(Canvas& canvas, const Art& art, const std::string& padStyle) const {
    if (!screen_) {
        pad_.draw(canvas, art, padStyle);
        return;
    }
    if (!stick_) return;
    const bool held = stickFinger_ >= 0;
    const int z = zoom_;
    circle(canvas, baseX_, baseY_, kStickRadius * z, z, kBack);
    circle(canvas, held ? knobX_ : baseX_, held ? knobY_ : baseY_, kKnobRadius * z, z, held ? kBackHeld : kStickIdle);
}

}  // namespace pv
