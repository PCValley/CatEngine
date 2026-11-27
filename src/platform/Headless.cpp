#include "platform/Platform.h"

#include <sstream>
#include <vector>

namespace pv {

namespace {

class HeadlessPlatform : public Platform {
public:
    HeadlessPlatform(int width, int height, int frames, const std::string& keys)
        : width_(width), height_(height), frames_(frames) {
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
        std::string key = frame_ < static_cast<int>(timeline_.size()) ? timeline_[frame_] : "";
        std::string previous = frame_ > 0 && frame_ - 1 < static_cast<int>(timeline_.size()) ? timeline_[frame_ - 1] : "";
        if (!key.empty()) {
            input.down.insert(key);
            if (key != previous) input.pressed.insert(key);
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

private:
    int width_;
    int height_;
    int frames_;
    int frame_ = 0;
    std::vector<std::string> timeline_;
};

}  // namespace

std::unique_ptr<Platform> createHeadlessPlatform(int width, int height, int frames, const std::string& keys) {
    return std::make_unique<HeadlessPlatform>(width, height, frames, keys);
}

}  // namespace pv
