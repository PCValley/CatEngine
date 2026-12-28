#pragma once

#include <atomic>
#include <memory>
#include <string>

#include "audio/Audio.h"
#include "platform/Platform.h"
#include "core/Settings.h"
#include "render/Art.h"
#include "render/Canvas.h"
#include "script/Host.h"
#include "script/VaLang.h"

namespace pv {

struct EngineOptions {
    std::string gameDir;               // folder with scripts/ and assets/. Empty = the game folder next to the program
    std::string exePath;               // the program's path, used to find the game folder
    // What the game is called and where it saves. Empty = what the build set, see core/GameInfo.h.
    std::string gameName;
    std::string gameLogo;
    std::string saveFolder;
    bool headless = false;
    int headlessFrames = 600;
    std::string headlessKeys;          // see createHeadlessPlatform
    std::string headlessMouse;
    bool headlessTouch = false;        // the mouse schedule is a finger
    std::string screenshot;            // if set, the last frame is written to this PNG on exit
    int scale = 3;                     // window = 480x270 * scale, unless windowW/windowH are set
    int windowW = 0;                   // 0 = derive from scale
    int windowH = 0;
    bool fullscreen = false;           // F11 toggles this at runtime
    std::string exportSprites;         // if set, write every sprite as PNG here and exit
    std::string date;                  // if set (YYYY-MM-DD), local_date() returns this instead of today
};

// Owns the window, the framebuffer and the script VM, and runs the main loop.
//
// Script hooks (all optional; missing ones are skipped):
//   init()          once, after main.va loads
//   update(dt)      fixed 60 Hz step, dt = 1/60
//   draw()          once per rendered frame
class Engine {
public:
    explicit Engine(EngineOptions options);
    ~Engine();

    // Returns the process exit code: 0 on success, 1 if a script error stopped the game.
    int run();

    // Size of the design layout. Scripts scale their art by ZOOM so the picture fills the window.
    static constexpr int kWidth = 480;
    static constexpr int kHeight = 270;

private:
    void callHook(const char* name, std::vector<va::Value> args);
    // Matches the framebuffer and the script globals SCREEN_W, SCREEN_H and ZOOM to the window.
    void syncToWindow();
    // Uses the game's own mouse icon, if it has an assets/sprites/mouse.png.
    void loadWindowIcon();
    void loadMouseIcon();
    // Puts the finished canvas on screen, with the game's mouse icon over it.
    void showFrame();
    // Draws one frame of the loading screen. Returns false when the window was closed.
    bool splashFrame(double progress, const std::string& status);
    // The start-up sequence in a window: the game's logo, the loading screen if the game is still
    // booting, then the CatEngine logo with its sound. Returns false when the window was closed.
    bool startUp();
    // Reads the keys pressed during the start-up screens. F11 toggles fullscreen. Any other key returns true,
    // so it can skip a logo. The keys are then cleared, so they do not reach the game.
    bool introKeyPressed();
    // Loads the game scripts and runs their init hook.
    void boot();
    void drawGameLogo();
    void drawCatEngineLogo();
    void drawError(const std::string& message);
    // Folder with scripts/ and assets/.
    std::string gameRoot_;
    Settings settings_;

    EngineOptions options_;
    Canvas canvas_;
    Art art_;
    Sprite mouseIcon_;  // empty when the game uses the system's pointer
    Input raw_;    // what the platform reports: physical keys and gamepad names
    Input input_;  // what scripts read: action names, mapped through input_.binds
    // How many updates each gamepad direction (up, down, left, right) has been held, for repeating it.
    int padHeld_[4] = {0, 0, 0, 0};
    void repeatPadDirections();
    Audio audio_;
    HostState host_;
    va::Interp interp_;
    std::unique_ptr<Platform> platform_;
    std::string error_;  // non-empty once a script has failed; the game freezes and shows it
    bool gameMissing_ = false;  // the game folder isn't there, so error_ says how to fix that, not the script
    // True while the scripts load on another thread. The script globals are left alone then.
    std::atomic<bool> loading_{false};
};

}  // namespace pv
