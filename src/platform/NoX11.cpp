#include "platform/Platform.h"

namespace pv {

// Used when the build has no X11 support: windowed mode is unavailable, headless still works.
std::unique_ptr<Platform> createX11Platform(int, int, bool, const std::string&) {
    return nullptr;
}

}  // namespace pv
