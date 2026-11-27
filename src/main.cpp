#include <cstdlib>
#include <iostream>
#include <string>

#include "core/CrashTrace.h"
#include "core/Engine.h"
#include "core/Version.h"

namespace {

void printUsage() {
    std::cout << "usage: pcvalley [options]\n"
                 "  --game DIR         game folder with scripts/ and assets/\n"
                 "                     (default: game/ next to the program)\n"
                 "  --scale N          window scale factor (default: 3)\n"
                 "  --size WxH         window size in pixels (overrides --scale), e.g. 1920x1080\n"
                 "  --fullscreen       start fullscreen (F11 toggles)\n"
                 "  --export-sprites DIR  write all sprites as PNG files and exit\n"
                 "  --headless         run without a window\n"
                 "  --frames N         headless: number of frames to run (default: 600)\n"
                 "  --keys SPEC        headless: key schedule, e.g. \"right*60,e\"\n"
                 "  --screenshot FILE  write the last frame to a PNG on exit\n";
}

}  // namespace

int main(int argc, char** argv) {
    pv::installCrashTrace();
    pv::EngineOptions options;
    options.exePath = argc > 0 ? argv[0] : "";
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
            std::cout << "PCValley " << pv::kVersion << (pv::kDevBuild ? " (dev)" : "") << "\n";
            return 0;
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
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
        } else if (arg == "--screenshot") {
            options.screenshot = next();
        } else {
            std::cerr << "unknown option: " << arg << "\n";
            printUsage();
            return 2;
        }
    }

    pv::Engine engine(options);
    return engine.run();
}
