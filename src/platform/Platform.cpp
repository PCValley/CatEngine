#include "platform/Platform.h"

#include "core/GameInfo.h"

#include <cstdlib>
#include <iostream>

namespace pv {

// The setting decides. PCVALLEY_BACKEND (for testing) overrides it.
std::unique_ptr<Platform> createWindowPlatform(int windowW, int windowH, bool fullscreen, const std::string& title,
                                               const std::string& backend) {
#if defined(_WIN32)
    // Windows has one window system, so the backend setting doesn't apply.
    (void)backend;
    if (auto win = createWin32Platform(windowW, windowH, fullscreen, title)) return win;
    std::cerr << gameInfo().name << ": could not open a window.\n";
    return nullptr;
#elif defined(PV_PS4)
    // The PS4 has one screen and no windows.
    (void)windowW, (void)windowH, (void)fullscreen, (void)title, (void)backend;
    if (auto ps4 = createPs4Platform()) return ps4;
    std::cerr << gameInfo().name << ": could not open the screen.\n";
    return nullptr;
#elif defined(__ANDROID__)
    // An Android app has one screen and no windows.
    (void)windowW, (void)windowH, (void)fullscreen, (void)title, (void)backend;
    return createAndroidPlatform();
#elif defined(__APPLE__)
    // macOS has one window system, so the backend setting doesn't apply.
    (void)backend;
    if (auto cocoa = createCocoaPlatform(windowW, windowH, fullscreen, title)) return cocoa;
    std::cerr << gameInfo().name << ": could not open a window.\n";
    return nullptr;
#else
    const char* forced = std::getenv("PCVALLEY_BACKEND");
    std::string choice = forced ? forced : backend;

    if (choice == "x11") {
        if (auto x11 = createX11Platform(windowW, windowH, fullscreen, title)) return x11;
        std::cerr << gameInfo().name << ": X11 is not available, trying Wayland.\n";
        return createWaylandPlatform(windowW, windowH, fullscreen, title);
    }

    // "auto" and "wayland": Wayland if a Wayland display can be reached right now.
    if (auto wayland = createWaylandPlatform(windowW, windowH, fullscreen, title)) return wayland;
    if (choice == "wayland") std::cerr << gameInfo().name << ": Wayland is not available, using X11.\n";
    return createX11Platform(windowW, windowH, fullscreen, title);
#endif
}

}  // namespace pv
