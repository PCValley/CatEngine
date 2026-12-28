#include "core/Engine.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <sstream>

#include "core/GameInfo.h"
#include "core/Settings.h"
#include "core/Version.h"
#include "render/EngineLogo.h"
#include "render/Png.h"

#ifdef PV_PS4
#include <orbis/libkernel.h>
#endif

#if defined(PV_PS4) || defined(__ANDROID__)
#define PV_BOOT_ON_MAIN_THREAD
#endif

namespace pv {

namespace {

#ifdef PV_PS4
// Real time in microseconds since the game started. steady_clock can't be used on the PS4: the C library numbers its
// clocks as Linux does, and the PS4's kernel (FreeBSD) reads Linux's monotonic clock as the time spent on the CPU,
// which hardly moves while the game waits for the next frame.
struct Clock {
    using duration = std::chrono::microseconds;
    using rep = duration::rep;
    using period = duration::period;
    using time_point = std::chrono::time_point<Clock>;
    static time_point now() { return time_point(duration(static_cast<rep>(sceKernelGetProcessTime()))); }
};
#else
using Clock = std::chrono::steady_clock;
#endif

// Turns raw keys into action names. A physical key bound to an action gives that action. A key that
// is an action's own default but has been moved elsewhere does nothing. Any other key (enter, f11) keeps its name.
// Gamepad buttons go through `padBinds`, and the gamepad's directions are always the directions.
std::unordered_set<std::string> mapKeys(const std::unordered_set<std::string>& raw,
                                        const std::map<std::string, std::string>& binds,
                                        const std::map<std::string, std::string>& padBinds) {
    std::unordered_set<std::string> out;
    for (const std::string& name : raw) {
        if (name.rfind("pad:", 0) == 0) {
            const std::string button = name.substr(4);
            if (button == "up" || button == "down" || button == "left" || button == "right") {
                out.insert(button);
                continue;
            }
            for (const auto& [action, bound] : padBinds) {
                if (bound == button) out.insert(action);
            }
            continue;
        }
        bool bound = false;
        for (const auto& [action, physical] : binds) {
            if (physical == name) {
                out.insert(action);
                bound = true;
            }
        }
        if (bound) continue;
        auto moved = binds.find(name);
        if (moved != binds.end() && moved->second != name) continue;
        out.insert(name);
    }
    return out;
}

constexpr double kStep = 1.0 / 60.0;  // seconds per game update
constexpr int kMaxStepsPerFrame = 5;  // avoid a spiral of death after a long stall
// The game folder: --game if given, otherwise "game" next to the program (or one level up,
// for a build/ folder inside the project). In a macOS .app it is in Contents/Resources. Falls back to "game" in the current folder.
std::string findGameFolder(const std::string& exePath, const std::string& explicitDir) {
    if (!explicitDir.empty()) return explicitDir;
#ifdef PV_PS4
    // The game's package is mounted at /app0.
    (void)exePath;
    return "/app0/game";
#endif
    std::filesystem::path exeDir = std::filesystem::absolute(exePath.empty() ? "." : exePath).parent_path();
    const std::filesystem::path candidates[] = {exeDir / "game", exeDir / ".." / "game",
                                                exeDir / ".." / "Resources" / "game", std::filesystem::path("game")};
    for (const auto& candidate : candidates) {
        if (std::filesystem::is_directory(candidate / "scripts")) return candidate.lexically_normal().string();
    }
    return (exeDir / "game").lexically_normal().string();
}

// Where saves go, per platform:
//   Windows: Saves\ in the settings folder
//   macOS and Linux: saves/ in the settings folder (see configDirectory)
//   PS4: saves/ in /data/<game> (see configDirectory)
//   Android: saves/ in the app's own storage (see main_android.cpp)
std::string saveDirectory() {
#if defined(_WIN32)
    return (std::filesystem::path(configDirectory()) / "Saves").string();
#else
    return (std::filesystem::path(configDirectory()) / "saves").string();
#endif
}

// How long each logo of the start-up sequence stays on screen, in seconds.
constexpr double kGameLogoSeconds = 2.0;
constexpr double kCatEngineLogoSeconds = 2.4;

// Whole-number scale for art and text: the largest that still fits the 480x270 design size.
int zoomFor(int w, int h) {
    return std::max(1, std::min(w / Engine::kWidth, h / Engine::kHeight));
}

}  // namespace

Engine::Engine(EngineOptions options)
    : options_(std::move(options)), canvas_(kWidth, kHeight) {
    setGameInfo(options_.gameName, options_.gameLogo, options_.saveFolder);
#ifdef PV_PS4
    // The PS4 has no terminal, so errors go to a file that FTP can reach.
    std::freopen((configDirectory() + "/log.txt").c_str(), "w", stderr);
#endif
    settings_.load(configDirectory());
    int windowW = options_.windowW > 0 ? options_.windowW : kWidth * options_.scale;
    int windowH = options_.windowH > 0 ? options_.windowH : kHeight * options_.scale;
    if (options_.headless) {
        platform_ = createHeadlessPlatform(windowW, windowH, options_.headlessFrames, options_.headlessKeys,
                                            options_.headlessMouse, options_.headlessTouch);
    } else {
        std::string title = gameInfo().name + " " + kVersion + (kDevBuild ? " (dev)" : "");
        platform_ = createWindowPlatform(windowW, windowH, options_.fullscreen, title,
                                         settings_.get("backend", "auto"));
    }

    gameRoot_ = findGameFolder(options_.exePath, options_.gameDir);

    host_.canvas = &canvas_;
    host_.art = &art_;
    host_.input = &input_;
    host_.rawInput = &raw_;
    host_.dataDir = saveDirectory();
    host_.gameDir = gameRoot_;
    host_.configDir = configDirectory();
    host_.settings = &settings_;
    host_.audio = &audio_;
    host_.date = options_.date;
    // A folder that can't be made shows up later, as saves that fail.
    std::error_code ec;
    std::filesystem::create_directories(host_.dataDir, ec);
    registerHost(interp_, host_);
    // Scripts read these: VERSION for the title screen, DEV_BUILD for the debug line.
    interp_.setGlobal("GAME_NAME", va::Value(gameInfo().name));
    interp_.setGlobal("VERSION", va::Value(std::string(kVersion)));
    interp_.setGlobal("DEV_BUILD", va::Value(kDevBuild));
    // Settings > About shows these.
    interp_.setGlobal("GAME_VERSION", va::Value(std::string(kVersion)));
    interp_.setGlobal("GAME_BUILD", va::Value(std::string(kGameBuild)));
    interp_.setGlobal("ENGINE_VERSION", va::Value(std::string(kEngineVersion)));
    interp_.setGlobal("ENGINE_BUILD", va::Value(std::string(kEngineBuild)));
    interp_.setGlobal("BUILD_DATE", va::Value(std::string(kBuildDate)));
    syncToWindow();
}

Engine::~Engine() = default;

bool Engine::splashFrame(double progress, const std::string& status) {
    auto rgb = [](uint8_t r, uint8_t g, uint8_t b) { return rgba(r, g, b, 255); };
    if (!platform_->poll(raw_)) return false;
    // Keys pressed on the start-up screen are not game input.
    introKeyPressed();
    syncToWindow();
    const int w = canvas_.width();
    const int h = canvas_.height();
    const int z = zoomFor(w, h);
    canvas_.clear(rgba(14, 16, 28));
    const std::string name = "CATENGINE";
    canvas_.drawText(name, (w - Canvas::textWidth(name, 3 * z)) / 2, h * 2 / 5, rgb(255, 220, 120), 3 * z);
    const std::string game = gameNameCapitals();
    canvas_.drawText(game, (w - Canvas::textWidth(game, z)) / 2, h * 2 / 5 + 28 * z, rgb(200, 200, 215), z);
    canvas_.drawText(status, (w - Canvas::textWidth(status, z)) / 2, h * 3 / 5, rgb(150, 150, 170), z);
    const int barW = w / 3;
    const int barX = (w - barW) / 2;
    const int barY = h * 3 / 5 + 14 * z;
    canvas_.fillRect(barX, barY, barW, 5 * z, rgb(40, 44, 60));
    canvas_.fillRect(barX, barY, static_cast<int>(barW * std::clamp(progress, 0.0, 1.0)), 5 * z, rgb(255, 220, 120));
    showFrame();
    return true;
}

void Engine::loadWindowIcon() {
    // Like the mouse icon, there only is one when the game brought icon.png.
    if (art_.has("icon")) platform_->setIcon(*art_.find("icon"));
}

void Engine::loadMouseIcon() {
    // The engine has no "mouse" sprite of its own, so there only is one when the game brought mouse.png.
    if (!art_.has("mouse")) return;
    mouseIcon_ = *art_.find("mouse");
    platform_->hidePointer();
    raw_.mouse.wanted = input_.mouse.wanted = true;
}

void Engine::showFrame() {
    // The icon goes over everything else. Its top left pixel is the one that points.
    // A finger needs no pointer.
    if (mouseIcon_.w > 0 && raw_.mouse.inside && !raw_.touch.active) {
        canvas_.blit(mouseIcon_, raw_.mouse.x, raw_.mouse.y, false, zoomFor(canvas_.width(), canvas_.height()));
    }
    platform_->present(canvas_);
}

void Engine::boot() {
    // Without its folder the game can't start. This happens most often on Windows when the program is opened from
    // inside its zip: Explorer copies only the program to a temporary folder, without the game folder.
    if (!std::filesystem::is_regular_file(std::filesystem::path(gameRoot_) / "scripts" / "main.va")) {
        gameMissing_ = true;
        error_ = "THE GAME FOLDER WAS NOT FOUND NEXT TO THE PROGRAM.\n\n"
                 "IF YOU OPENED IT FROM INSIDE A ZIP FILE, EXTRACT THE WHOLE ZIP FIRST (RIGHT-CLICK IT AND CHOOSE "
                 "EXTRACT ALL), THEN START THE GAME FROM THE EXTRACTED FOLDER.\n\n"
                 "OTHERWISE, KEEP THE GAME FOLDER NEXT TO THE PROGRAM.";
        std::cerr << "game folder not found: " << gameRoot_ << "\n";
        return;
    }
    try {
        interp_.loadFile(gameRoot_ + "/scripts/main.va");
    } catch (const std::exception& e) {
        error_ = e.what();
        std::cerr << error_ << "\n";
    }
    callHook("init", {});
}

void Engine::drawGameLogo() {
    syncToWindow();
    const int w = canvas_.width();
    const int h = canvas_.height();
    const int z = zoomFor(w, h);
    auto rgb = [](uint8_t r, uint8_t g, uint8_t b) { return rgba(r, g, b, 255); };
    canvas_.clear(rgb(0, 0, 0));
    const std::string& title = gameInfo().logo;
    // Three times the text size, or less for a name too long to fit.
    int size = 3 * z;
    while (size > 1 && Canvas::textWidth(title, size) > w - 16 * z) --size;
    const int tw = Canvas::textWidth(title, size);
    canvas_.drawText(title, (w - tw) / 2, h / 2 - 14 * z, rgb(255, 220, 120), size);
    canvas_.fillRect((w - tw) / 2, h / 2 + 12 * z, tw, 2 * z, rgb(255, 220, 120));
    showFrame();
}

void Engine::drawCatEngineLogo() {
    syncToWindow();
    // The logo is a square drawn at the design height, then scaled up to the window, as the game scene is.
    const int side = kHeight;
    Canvas logo(side, side);
    drawEngineLogo(logo, art_);
    const int w = canvas_.width();
    const int h = canvas_.height();
    const int z = zoomFor(w, h);
    Sprite frame;
    frame.w = side;
    frame.h = side;
    frame.pixels = logo.pixels();
    canvas_.clear(rgba(0, 0, 0, 255));
    canvas_.blit(frame, (w - side * z) / 2, (h - side * z) / 2, false, z);
    showFrame();
}

// The start-up sequence. The game boots on a background thread while the game's logo plays. Once the
// logo is done, the loading screen shows only if the game still needs time. Then the CatEngine logo plays
// with its sound. A key press skips a logo.
bool Engine::introKeyPressed() {
    if (raw_.pressed.count("f11")) platform_->toggleFullscreen();
    bool other = raw_.tapped;
    raw_.tapped = false;
    for (const std::string& key : raw_.pressed) {
        if (key != "f11") other = true;
    }
    raw_.pressed.clear();
    raw_.down.clear();
    raw_.mouse.down.clear();
    raw_.mouse.clearChanges();
    return other;
}

bool Engine::startUp() {
    std::atomic<bool> booted{false};
#ifdef PV_BOOT_ON_MAIN_THREAD
    // Threads may get a small stack on the PS4 and on Android, which reading the scripts could run out of. The game
    // boots on this thread instead, behind a loading screen that stands still.
    std::thread loader;
#else
    loading_ = true;
    std::thread loader([this, &booted] {
        boot();
        loading_ = false;
        booted = true;
    });
#endif
    // The loader must finish before this returns, however it returns.
    struct Join {
        std::thread& t;
        ~Join() {
            if (t.joinable()) t.join();
        }
    } join{loader};

    const auto start = Clock::now();
    auto elapsed = [&] { return std::chrono::duration<double>(Clock::now() - start).count(); };
    auto wait = [] { std::this_thread::sleep_for(std::chrono::milliseconds(16)); };

    // 1. The game's logo. It is drawn every frame, so it follows the window when it changes size.
    bool skip = false;
    while (elapsed() < kGameLogoSeconds && !skip) {
        if (!platform_->poll(raw_)) return false;
        skip = introKeyPressed();
        drawGameLogo();
        wait();
    }

    // 2. The loading screen, only while the game is still booting.
#ifdef PV_BOOT_ON_MAIN_THREAD
    if (!splashFrame(0.0, "LOADING")) return false;
    boot();
    booted = true;
#endif
    const auto loadStart = Clock::now();
    while (!booted) {
        const double t = std::chrono::duration<double>(Clock::now() - loadStart).count();
        if (!splashFrame(std::fmod(t, 1.0), "LOADING")) return false;
        wait();
    }
    if (loader.joinable()) loader.join();

    // 3. The CatEngine logo, with its sound.
    callHook("intro_sound", {});
    const auto engineStart = Clock::now();
    skip = false;
    while (!skip && std::chrono::duration<double>(Clock::now() - engineStart).count() <
                        kCatEngineLogoSeconds) {
        if (!platform_->poll(raw_)) return false;
        skip = introKeyPressed();
        drawCatEngineLogo();
        wait();
    }
    return true;
}

int Engine::run() {
    // Real art: any PNG in the game's sprite folder replaces the generated sprite with that name.
    art_.loadDirectory(gameRoot_ + "/assets/sprites");
    if (!options_.exportSprites.empty()) {
        int written = art_.exportAll(options_.exportSprites);
        std::cout << "wrote " << written << " sprites to " << options_.exportSprites << "\n";
        return 0;
    }
    if (!platform_) {
        std::cerr << gameInfo().name << ": could not open a display. Set DISPLAY, or run with --headless.\n";
        return 1;
    }

    loadWindowIcon();
    loadMouseIcon();
    if (options_.headless) {
        // Tests and screenshots boot at once, with no start-up sequence.
        boot();
    } else if (!startUp()) {
        return 0;
    }

    // A phone may close the game while the player is in another app, so its scripts get a chance to save first.
    platform_->onLeave = [this] { callHook("leave", {}); };
    const bool fixed = platform_->fixedStep();
    auto last = Clock::now();
    double accumulator = 0;
#ifdef __ANDROID__
    input_.lastPad = true;  // phones have no keyboard, so the hints start with controller buttons
#endif

    while (platform_->poll(raw_)) {
        const auto frameStart = Clock::now();
        input_.padPressed = raw_.padPressed;
        input_.padStyle = raw_.padStyle;
        input_.down = mapKeys(raw_.down, input_.binds, input_.padBinds);
        input_.pressed = mapKeys(raw_.pressed, input_.binds, input_.padBinds);
        raw_.mouse.wanted = input_.mouse.wanted;
        input_.mouse = raw_.mouse;
        raw_.touch.screen = input_.touch.screen;
        raw_.touch.stick = input_.touch.stick;
        input_.touch = raw_.touch;
        // Whichever device was used last decides which buttons the hints show. Only a keyboard key switches back to the
        // keyboard: a controller press can still be in `pressed` a frame later, when it is no longer new. The PS4 has
        // the controller only.
#ifdef PV_PS4
        input_.lastPad = true;
#else
        if (raw_.padPressed) {
            input_.lastPad = true;
        } else {
            for (const std::string& key : raw_.pressed) {
                if (key.rfind("pad:", 0) != 0) input_.lastPad = false;
            }
        }
#endif
        syncToWindow();
        double frameTime = kStep;
        if (!fixed) {
            auto now = Clock::now();
            frameTime = std::chrono::duration<double>(now - last).count();
            last = now;
#ifdef __ANDROID__
            // Back from the background: the game stood still, so don't make up for the time away.
            frameTime = std::min(frameTime, kStep * kMaxStepsPerFrame);
#endif
        }
        accumulator += frameTime;

        if (raw_.pressed.count("f11")) {
            platform_->toggleFullscreen();
            raw_.pressed.erase("f11");
            input_.pressed.erase("f11");
        }

        int steps = 0;
        while (accumulator >= kStep && steps < kMaxStepsPerFrame) {
            accumulator -= kStep;
            ++steps;
        }
        for (int i = 0; i < steps && error_.empty(); ++i) {
            host_.elapsed += kStep;
            repeatPadDirections();
            callHook("update", {kStep});
            // "Pressed" means since the last update, so clear it once an update has seen it.
            raw_.pressed.clear();
            input_.pressed.clear();
            raw_.mouse.clearChanges();
            input_.mouse.clearChanges();
        }
        if (host_.quit) break;

        canvas_.clear(rgba(0, 0, 0));
        if (error_.empty()) callHook("draw", {});
        if (!error_.empty()) drawError(error_);
        platform_->drawControls(canvas_, art_);

        showFrame();
        if (host_.quit) break;

        // Real windows: wait out the rest of the frame, so the game draws at most 60 frames a second.
        // Without this the loop runs flat out and uses a whole CPU core (and, on Wayland, floods the compositor).
        // sleep_for, not sleep_until: with the PS4's own clock, libc++'s sleep_until waits on a condition variable,
        // which fails there and ends the program.
        if (!fixed) {
            const auto left = frameStart + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(kStep)) -
                              Clock::now();
            if (left > Clock::duration::zero()) std::this_thread::sleep_for(left);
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
    // The loading thread owns the scripts until it is done. The next frame after that sets these.
    if (loading_) return;

    int zoom = zoomFor(w, h);
    interp_.setGlobal("SCREEN_W", static_cast<double>(w));
    interp_.setGlobal("SCREEN_H", static_cast<double>(h));
    interp_.setGlobal("ZOOM", static_cast<double>(zoom));
}

void Engine::drawError(const std::string& message) {
    int zoom = zoomFor(canvas_.width(), canvas_.height());
    int line = 10 * zoom;
    canvas_.fillRect(0, 0, canvas_.width(), canvas_.height(), rgba(40, 0, 0, 230));
    canvas_.drawText(gameMissing_ ? "GAME FILES NOT FOUND" : "SCRIPT ERROR", 8 * zoom, 8 * zoom,
                     rgba(255, 120, 120), 2 * zoom);
    int y = 32 * zoom;
    // Lines break at "\n", and long ones at the last space that fits (or mid-word, for a path with no spaces).
    constexpr size_t kLineWidth = 76;
    size_t start = 0;
    while (start <= message.size()) {
        size_t end = message.find('\n', start);
        if (end == std::string::npos) end = message.size();
        std::string rest = message.substr(start, end - start);
        while (rest.size() > kLineWidth) {
            size_t cut = rest.rfind(' ', kLineWidth);
            if (cut == std::string::npos || cut == 0) cut = kLineWidth;
            canvas_.drawText(rest.substr(0, cut), 8 * zoom, y, rgba(255, 235, 235), zoom);
            y += line;
            rest = rest.substr(cut == kLineWidth && rest[cut] != ' ' ? cut : cut + 1);
        }
        canvas_.drawText(rest, 8 * zoom, y, rgba(255, 235, 235), zoom);
        y += line;
        start = end + 1;
    }
    if (!gameMissing_) {
        canvas_.drawText("FIX THE SCRIPT AND RESTART", 8 * zoom, y + 8 * zoom, rgba(255, 210, 120), zoom);
    }
}

void Engine::repeatPadDirections() {
    static const char* const kDirections[4] = {"up", "down", "left", "right"};
    for (int i = 0; i < 4; ++i) {
        if (!raw_.down.count(std::string("pad:") + kDirections[i])) {
            padHeld_[i] = 0;
            continue;
        }
        const int held = ++padHeld_[i];
        const int delay = input_.repeatDelay;
        if (delay > 0 && held >= delay && (held - delay) % input_.repeatEvery == 0) input_.pressed.insert(kDirections[i]);
    }
}

}  // namespace pv
