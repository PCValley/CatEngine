#include "platform/Platform.h"
#include "platform/Touch.h"

#include <sstream>
#include <stdexcept>
#include <vector>

namespace pv {

namespace {

struct MouseFrame {
    int x = 0;
    int y = 0;
    double wheel = 0;
    std::vector<std::string> buttons;
    std::vector<Finger> fingers;  // more fingers beside the pointer, with --touch
};

// Expands "100:80*5,100:80+left*2" into one entry per frame.
std::vector<MouseFrame> readMouse(const std::string& spec) {
    std::vector<MouseFrame> out;
    std::stringstream ss(spec);
    std::string part;
    while (std::getline(ss, part, ',')) {
        if (part.empty()) continue;
        try {
            int count = 1;
            const auto star = part.find('*');
            if (star != std::string::npos) count = std::stoi(part.substr(star + 1));
            std::stringstream pieces(part.substr(0, star));
            std::string piece;
            std::getline(pieces, piece, '+');
            const auto colon = piece.find(':');
            if (colon == std::string::npos) throw std::invalid_argument("no position");
            MouseFrame frame;
            frame.x = std::stoi(piece.substr(0, colon));
            frame.y = std::stoi(piece.substr(colon + 1));
            while (std::getline(pieces, piece, '+')) {
                if (piece.rfind("wheel", 0) == 0) {
                    frame.wheel = std::stod(piece.substr(5));
                } else if (piece == "left" || piece == "middle" || piece == "right") {
                    frame.buttons.push_back(piece);
                } else if (const auto at = piece.find(':'); piece.rfind("finger", 0) == 0 && at != std::string::npos) {
                    frame.fingers.push_back({1, std::stoi(piece.substr(6, at - 6)), std::stoi(piece.substr(at + 1))});
                } else {
                    throw std::invalid_argument("unknown button");
                }
            }
            for (int i = 0; i < count; ++i) out.push_back(frame);
        } catch (const std::exception&) {
            throw std::invalid_argument("--mouse: can't read \"" + part + "\", expected X:Y[+left][+wheel1][*N]");
        }
    }
    return out;
}

class HeadlessPlatform : public Platform {
public:
    HeadlessPlatform(int width, int height, int frames, const std::string& keys, const std::string& mouse,
                     bool touch)
        : width_(width), height_(height), frames_(frames), mouse_(readMouse(mouse)), touch_(touch) {
        // Expand "right*3,e" into one entry per frame ("" means no key held).
        std::stringstream ss(keys);
        std::string part;
        while (std::getline(ss, part, ',')) {
            if (part.empty()) continue;
            std::string key = part;
            int count = 1;
            auto star = part.find('*');
            if (star != std::string::npos) {
                key = part.substr(0, star);
                count = std::stoi(part.substr(star + 1));
            }
            for (int i = 0; i < count; ++i) timeline_.push_back(key);
        }
    }

    bool poll(Input& input) override {
        if (frame_ >= frames_) return false;
        input.down.clear();
        input.padPressed = false;
        std::string key = frame_ < static_cast<int>(timeline_.size()) ? timeline_[frame_] : "";
        std::string previous = frame_ > 0 && frame_ - 1 < static_cast<int>(timeline_.size()) ? timeline_[frame_ - 1] : "";
        if (!key.empty()) {
            input.down.insert(key);
            if (key != previous) {
                input.pressed.insert(key);
                // "pad:" keys stand for a gamepad, so hints show its buttons, as with a real one.
                if (key.rfind("pad:", 0) == 0) {
                    input.padPressed = true;
                    input.padStyle = "xbox";
                }
            }
        }
        if (touch_) {
            pollFingers(input);
        } else {
            pollMouse(input.mouse);
        }
        ++frame_;
        return true;
    }

    void present(const Canvas&) override {}

    void windowSize(int& w, int& h) const override {
        w = width_;
        h = height_;
    }

    bool fixedStep() const override { return true; }

    void drawControls(Canvas& canvas, const Art& art) override {
        if (touch_) screen_.draw(canvas, art, "xbox");
    }

private:
    // The left button is a finger, and "finger" entries are more of them.
    void pollFingers(Input& input) {
        input.touch.active = true;
        screen_.layout(width_, height_, {});
        std::vector<Finger> fingers;
        if (frame_ < static_cast<int>(mouse_.size())) {
            const MouseFrame& now = mouse_[static_cast<size_t>(frame_)];
            if (!now.buttons.empty()) fingers.push_back({0, now.x, now.y});
            fingers.insert(fingers.end(), now.fingers.begin(), now.fingers.end());
        }
        screen_.update(fingers, input);
        std::set<std::string> held;
        for (const std::string& name : screen_.held()) held.insert("pad:" + name);
        for (const std::string& name : held) {
            input.down.insert(name);
            if (!held_.count(name)) input.pressed.insert(name);
        }
        held_ = held;
    }

    // After the schedule the pointer stays where it was, with no button held.
    void pollMouse(Mouse& mouse) {
        if (mouse_.empty()) return;
        MouseFrame now;
        const bool running = frame_ < static_cast<int>(mouse_.size());
        if (running) now = mouse_[static_cast<size_t>(frame_)];
        if (running) {
            mouse.x = now.x;
            mouse.y = now.y;
            mouse.inside = now.x >= 0 && now.y >= 0 && now.x < width_ && now.y < height_;
        }
        mouse.wheel += now.wheel;
        for (const char* button : {"left", "middle", "right"}) {
            bool held = false;
            for (const std::string& name : now.buttons) held = held || name == button;
            if (held) {
                mouse.press(button);
            } else {
                mouse.release(button);
            }
        }
    }

    int width_;
    int height_;
    int frames_;
    int frame_ = 0;
    std::vector<std::string> timeline_;
    std::vector<MouseFrame> mouse_;
    bool touch_;
    TouchScreen screen_;
    std::set<std::string> held_;  // on the on-screen gamepad, in the frame before
};

}  // namespace

std::unique_ptr<Platform> createHeadlessPlatform(int width, int height, int frames, const std::string& keys,
                                                 const std::string& mouse, bool touch) {
    return std::make_unique<HeadlessPlatform>(width, height, frames, keys, mouse, touch);
}

}  // namespace pv
