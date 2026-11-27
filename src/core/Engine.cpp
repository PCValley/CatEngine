#include "core/Engine.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <sstream>

#include "core/Settings.h"
#include "core/Version.h"
#include "render/Png.h"

namespace pv {

namespace {

constexpr double kStep = 1.0 / 60.0;  // seconds per game update
constexpr int kMaxStepsPerFrame = 5;  // avoid a spiral of death after a long stall
// The game folder: --game if given, otherwise "game" next to the program (or one level up,
// for a build/ folder inside the project). Falls back to "game" in the current folder.
std::string findGameFolder(const std::string& exePath, const std::string& explicitDir) {
    if (!explicitDir.empty()) return explicitDir;
    std::filesystem::path exeDir = std::filesystem::absolute(exePath.empty() ? "." : exePath).parent_path();
    const std::filesystem::path candidates[] = {exeDir / "game", exeDir / ".." / "game", std::filesystem::path("game")};
    for (const auto& candidate : candidates) {
        if (std::filesystem::is_directory(candidate / "scripts")) return candidate.lexically_normal().string();
    }
    return (exeDir / "game").lexically_normal().string();
}

// Where saves go, per platform:
//   Windows: Saves\ next to the program
//   macOS and Linux: ~/.pcvalley/saves/
//   Android: the app's data folder, saves/ (not wired up yet; see the port notes)
std::string saveDirectory() {
#if defined(_WIN32)
    return (std::filesystem::path(configDirectory()) / "Saves").string();
#else
    return (std::filesystem::path(configDirectory()) / "saves").string();
#endif
}

// Whole-number scale for art and text: the largest that still fits the 480x270 design size.
int zoomFor(int w, int h) {
    return std::max(1, std::min(w / Engine::kWidth, h / Engine::kHeight));
}

}  // namespace

Engine::Engine(EngineOptions options)
    : options_(std::move(options)), canvas_(kWidth, kHeight) {
    settings_.load(configDirectory());
    int windowW = options_.windowW > 0 ? options_.windowW : kWidth * options_.scale;
    int windowH = options_.windowH > 0 ? options_.windowH : kHeight * options_.scale;
    if (options_.headless) {
        platform_ = createHeadlessPlatform(windowW, windowH, options_.headlessFrames, options_.headlessKeys);
    } else {
        std::string title = std::string("PCValley ") + kVersion + (kDevBuild ? " (dev)" : "");
        platform_ = createWindowPlatform(windowW, windowH, options_.fullscreen, title,
                                         settings_.get("backend", "auto"));
    }

    gameRoot_ = findGameFolder(options_.exePath, options_.gameDir);

    // Real art: any PNG in the game's sprite folder replaces the generated sprite with that name.
    art_.loadDirectory(gameRoot_ + "/assets/sprites");

    host_.canvas = &canvas_;
    host_.art = &art_;
    host_.input = &input_;
    host_.dataDir = saveDirectory();
    host_.configDir = configDirectory();
    host_.settings = &settings_;
    host_.audio = &audio_;
    std::filesystem::create_directories(host_.dataDir);
    registerHost(interp_, host_);
    // Scripts read these: VERSION for the title screen, DEV_BUILD for the debug line.
    interp_.setGlobal("VERSION", va::Value(std::string(kVersion)));
    interp_.setGlobal("DEV_BUILD", va::Value(kDevBuild));
    syncToWindow();
}

Engine::~Engine() = default;

int Engine::run() {
    if (!options_.exportSprites.empty()) {
        int written = art_.exportAll(options_.exportSprites);
        std::cout << "wrote " << written << " sprites to " << options_.exportSprites << "\n";
        return 0;
    }
    if (!platform_) {
        std::cerr << "PCValley: could not open a display. Set DISPLAY, or run with --headless.\n";
        return 1;
    }

    try {
        interp_.loadFile(gameRoot_ + "/scripts/main.va");
    } catch (const std::exception& e) {
        error_ = e.what();
        std::cerr << error_ << "\n";
    }
    callHook("init", {});

    const bool fixed = platform_->fixedStep();
    auto last = std::chrono::steady_clock::now();
    double accumulator = 0;

    while (platform_->poll(input_)) {
        const auto frameStart = std::chrono::steady_clock::now();
        // Whichever device was used last decides which buttons the hints show.
        if (input_.padPressed) {
            input_.lastPad = true;
        } else if (!input_.pressed.empty()) {
            input_.lastPad = false;
        }
        syncToWindow();
        double frameTime = kStep;
        if (!fixed) {
            auto now = std::chrono::steady_clock::now();
            frameTime = std::chrono::duration<double>(now - last).count();
            last = now;
        }
        accumulator += frameTime;

        if (input_.pressed.count("f11")) {
            platform_->toggleFullscreen();
            input_.pressed.erase("f11");
        }

        int steps = 0;
        while (accumulator >= kStep && steps < kMaxStepsPerFrame) {
            accumulator -= kStep;
            ++steps;
        }
        for (int i = 0; i < steps && error_.empty(); ++i) {
            host_.elapsed += kStep;
            callHook("update", {kStep});
            // "Pressed" means since the last update, so clear it once an update has seen it.
            input_.pressed.clear();
        }
        if (host_.quit) break;

        canvas_.clear(rgba(0, 0, 0));
        if (error_.empty()) callHook("draw", {});
        if (!error_.empty()) drawError(error_);

        platform_->present(canvas_);
        if (host_.quit) break;

        // Real windows: wait out the rest of the frame, so the game draws at most 60 frames a second.
        // Without this the loop runs flat out and uses a whole CPU core (and, on Wayland, floods the compositor).
        if (!fixed) {
            std::this_thread::sleep_until(frameStart + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                                            std::chrono::duration<double>(kStep)));
        }
    }

    if (!options_.screenshot.empty() &&
        !writePng(options_.screenshot, canvas_.width(), canvas_.height(), canvas_.pixels())) {
        std::cerr << "could not write " << options_.screenshot << "\n";
    }
    return error_.empty() ? 0 : 1;
}

void Engine::callHook(const char* name, std::vector<va::Value> args) {
    if (!error_.empty()) return;
    try {
        interp_.callGlobal(name, std::move(args));
    } catch (const std::exception& e) {
        error_ = e.what();
        std::cerr << error_ << "\n";
    }
}

void Engine::syncToWindow() {
    int w = kWidth;
    int h = kHeight;
    if (platform_) platform_->windowSize(w, h);
    if (w < 1 || h < 1) return;
    if (w != canvas_.width() || h != canvas_.height()) canvas_ = Canvas(w, h);

    int zoom = zoomFor(w, h);
    interp_.setGlobal("SCREEN_W", static_cast<double>(w));
    interp_.setGlobal("SCREEN_H", static_cast<double>(h));
    interp_.setGlobal("ZOOM", static_cast<double>(zoom));
}

void Engine::drawError(const std::string& message) {
    int zoom = zoomFor(canvas_.width(), canvas_.height());
    int line = 10 * zoom;
    canvas_.fillRect(0, 0, canvas_.width(), canvas_.height(), rgba(40, 0, 0, 230));
    canvas_.drawText("SCRIPT ERROR", 8 * zoom, 8 * zoom, rgba(255, 120, 120), 2 * zoom);
    int y = 32 * zoom;
    constexpr size_t kLineWidth = 76;
    for (size_t pos = 0; pos < message.size(); pos += kLineWidth) {
        canvas_.drawText(message.substr(pos, kLineWidth), 8 * zoom, y, rgba(255, 235, 235), zoom);
        y += line;
    }
    canvas_.drawText("FIX THE SCRIPT AND RESTART", 8 * zoom, y + 8 * zoom, rgba(255, 210, 120), zoom);
}

}  // namespace pv
