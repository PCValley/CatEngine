#pragma once

#include <random>
#include <string>

#include "audio/Audio.h"
#include "core/Achievements.h"
#include "platform/Platform.h"
#include "render/Art.h"
#include "render/Canvas.h"
#include "script/VaLang.h"

namespace pv {

class Settings;

// Engine state that scripts can reach through host functions.
struct HostState {
    Settings* settings = nullptr;  // language, display backend, and other saved settings
    std::string configDir;         // where settings.txt and the first-launch marker live
    Canvas* canvas = nullptr;
    const Art* art = nullptr;
    Input* input = nullptr;          // the logical view; key_bind changes its bindings
    const Input* rawInput = nullptr; // the physical keys, for key_capture
    Audio* audio = nullptr;
    std::string dataDir;  // where write_file/read_file may read and write (relative paths only)
    std::mt19937 rng{1234};
    double elapsed = 0;   // seconds since start, updated by the engine
    Achievements achievements;  // the game's achievements, kept per save by the script (see docs/REUSING.md)
    bool quit = false;
};

// Exposes engine primitives to VaLang as global functions. See docs/VALANG.md (Host API).
void registerHost(va::Interp& interp, HostState& state);

}  // namespace pv
