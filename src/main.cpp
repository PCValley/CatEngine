#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

#include "core/CrashTrace.h"
#include "core/Engine.h"
#include "core/GameInfo.h"
#include "core/Version.h"

namespace {

void printUsage(const std::string& program) {
    std::cout << "usage: " << program << " [options]\n"
                 "  --game DIR         game folder with scripts/ and assets/\n"
                 "                     (default: game/ next to the program)\n"
                 "  --scale N          window scale factor (default: 3)\n"
                 "  --size WxH         window size in pixels (overrides --scale), e.g. 1920x1080\n"
                 "  --fullscreen       start fullscreen (F11 toggles)\n"
                 "  --export-sprites DIR  write all sprites as PNG files and exit\n"
                 "  --headless         run without a window\n"
                 "  --frames N         headless: number of frames to run (default: 600)\n"
                 "  --keys SPEC        headless: key schedule, e.g. \"right*60,e\"\n"
                 "  --mouse SPEC       headless: mouse schedule, e.g. \"100:80*5,100:80+left*2,100:80+wheel1\"\n"
                 "  --touch            headless: the mouse schedule is a finger on a touchscreen\n"
                 "  --screenshot FILE  write the last frame to a PNG on exit\n"
                 "  --date YYYY-MM-DD  pretend today is this date, to test seasonal things\n";
}

}  // namespace

int main(int argc, char** argv) {
    pv::installCrashTrace();
    pv::EngineOptions options;
    options.exePath = argc > 0 ? argv[0] : "";
    const std::string program = std::filesystem::path(options.exePath).stem().string();
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "missing value for " << arg << "\n";
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "--version") {
            std::cout << pv::gameInfo().name << " " << pv::kVersion << (pv::kDevBuild ? " (dev)" : "") << "\n";
            return 0;
        } else if (arg == "--help" || arg == "-h") {
            printUsage(program);
            return 0;
        } else if (arg == "--game") {
            options.gameDir = next();
        } else if (arg == "--scale") {
            options.scale = std::stoi(next());
        } else if (arg == "--size") {
            std::string size = next();
            auto x = size.find('x');
            if (x == std::string::npos) {
                std::cerr << "--size expects WxH, e.g. 1920x1080\n";
                return 2;
            }
            options.windowW = std::stoi(size.substr(0, x));
            options.windowH = std::stoi(size.substr(x + 1));
        } else if (arg == "--fullscreen") {
            options.fullscreen = true;
        } else if (arg == "--export-sprites") {
            options.exportSprites = next();
        } else if (arg == "--headless") {
            options.headless = true;
        } else if (arg == "--frames") {
            options.headlessFrames = std::stoi(next());
        } else if (arg == "--keys") {
            options.headlessKeys = next();
        } else if (arg == "--mouse") {
            options.headlessMouse = next();
        } else if (arg == "--touch") {
            options.headlessTouch = true;
        } else if (arg == "--date") {
            options.date = next();
            int y = 0, m = 0, d = 0;
            if (std::sscanf(options.date.c_str(), "%d-%d-%d", &y, &m, &d) != 3 || m < 1 || m > 12 || d < 1 || d > 31) {
                std::cerr << "--date expects YYYY-MM-DD, e.g. 2026-12-25\n";
                return 2;
            }
        } else if (arg == "--screenshot") {
            options.screenshot = next();
        } else {
            std::cerr << "unknown option: " << arg << "\n";
            printUsage(program);
            return 2;
        }
    }

    try {
        pv::Engine engine(options);
        return engine.run();
    } catch (const std::invalid_argument& e) {
        // A bad option, such as a mouse schedule that can't be read.
        std::cerr << e.what() << "\n";
        return 2;
    } catch (const std::exception& e) {
        // Anything else the engine didn't expect. On the PS4 this ends up in log.txt.
        std::cerr << pv::gameInfo().name << " stopped: " << e.what() << "\n";
        return 1;
    }
}
