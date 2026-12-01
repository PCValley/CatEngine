# Reusing CatEngine in another game

CatEngine is a small 2D engine: a window (X11, Wayland, Win32 or Cocoa), a 480x270 software canvas that is
scaled to the window, pixel-art sprites, a chiptune synth (PulseAudio, wave output or Core Audio), keyboard and gamepad input, saves and
settings, and VaLang, a small scripting language that holds the game's logic. The game lives in
scripts and assets. The engine is C++.

This guide covers how to build a new game on it, and what in the engine still belongs to PCValley
and needs changing first. File paths in this guide are relative to the root of this repository, unless
they start with `engine/`, which is the folder a game puts this repository in. The scripting language is described in [VALANG.md](VALANG.md).

## 1. Put the engine next to your game

Put this repository in a folder called `engine/` in your project, by copying it or adding it as a git
submodule. Your project's
`CMakeLists.txt` then looks like this:

```cmake
cmake_minimum_required(VERSION 3.16)
project(MyGame LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_subdirectory(engine)   # builds the library `catengine`

add_executable(mygame engine/src/main.cpp)
target_link_libraries(mygame PRIVATE catengine)

# Your game's version, shown on the engine's About page. Set these after add_subdirectory(),
# because the engine's target must exist first.
target_compile_definitions(catengine PUBLIC
    PV_VERSION="1.0.0"
    PV_GAME_BUILD="1"
    PV_BUILD_DATE="2026-01-01")
```

`src/main.cpp` is the launcher: it reads the command-line options and runs `pv::Engine`. Copy
it into your project, rename it if you like, and change the usage text. You can also write your own
`main()` that fills in `pv::EngineOptions` and calls `pv::Engine(options).run()`.

The engine's own version and build number come from `CMakeLists.txt`. The build number is the number
of commits in the engine's repository. Your game's build number comes from your
own repository, as the PCValley CMake file does for `game/`.

For a developer build with a debug line on screen, pass `PV_DEV_BUILD=1` to `catengine` as well.

## 2. Make the game folder

The engine loads `scripts/main.va` from the game folder. It looks for `--game DIR`, or else a folder
called `game` next to the program, or one level up. The layout is:

```
game/
  scripts/
    main.va          the entry point (required)
    ...              your other scripts, loaded with `import "file.va"`
  assets/
    sprites/*.png    optional: replaces a built-in sprite of the same name
```

`main.va` defines these functions. The engine calls them itself:

| Function | When |
|---|---|
| `init()` | once, after the scripts load |
| `update(dt)` | 60 times a second, `dt` in seconds |
| `draw()` | once per frame |
| `intro_sound()` | optional: when the CatEngine logo appears in the start-up sequence |

A missing function is not an error. `intro_sound` is simply skipped if you don't define it.

## 3. What the scripts can use

The full language and host reference is in [VALANG.md](VALANG.md). The common calls are:

- **Drawing:** `clear`, `fill_rect`, `stroke_rect`, `draw_text`, `text_width`, `draw_sprite`,
  `sprite_size`, `font_set`, `font_large`. Colours come from `rgb(r, g, b)` or `rgba(r, g, b, a)`.
- **Input:** `key_pressed`, `key_down`, `key_bind`, `key_binding`, `key_capture`. Scripts ask for
  *actions* by name (`"e"`, `"esc"`, `"up"`). The player's chosen physical key is mapped to the
  action by the engine, so your scripts never see the raw key. `key_capture` returns the next key
  pressed, which is how a Controls screen is built.
- **Sound:** `sfx_define` and `sfx_play` for short effects, and `music_define` and `music_play` for
  looping tracks. Both are synthesised, so there are no sound files to ship. `audio_set` turns
  music and sound on or off.
- **Settings and saves:** `setting_get`, `setting_set`, `settings_save`, `read_file`, `write_file`,
  `file_exists`, `list_saves`, `delete_save`.
- **Other:** `random`, `random_int`, `time_now`, `platform_name`, `quit`.
- **Achievements:** the engine counts and unlocks them, and the game gives the names, icons and
  screens. `ach_define(id, counter, need)` once at start-up, then `ach_set` and `ach_add` as things
  happen. Call `ach_check()` each update: it returns the ids unlocked by that call, so you can show
  a banner. `ach_has`, `ach_get` and `ach_count` read them back. Put `ach_unlocked_text()` and
  `ach_counters_text()` in your save file, and load them with `ach_load_unlocked` and
  `ach_load_counters`. Call `ach_reset()` before loading a save and when a new game starts, so
  each save keeps its own achievements.

Sprites are looked up by name. The engine has built-in procedural sprites in
`src/render/Art.cpp`. Any PNG in `game/assets/sprites/` with the same name replaces the
built-in one. To make your own sprites, add PNG files, or add a generator in `Art.cpp`.

## 4. Test it without a window

Run the game headless to test scripts, or to take screenshots for review:

```sh
./mygame --headless --frames 600 --keys "e*5,right*60" --screenshot frame.png
```

`--keys` takes a schedule: `key*N` holds a key for N frames. Consecutive identical entries count as
one press, so put a different key between them, as the tests in this repository do.

## 5. Things still named PCValley

The engine was written for PCValley first, so these are not yet configurable. Change them before you
ship a different game:

| Where | What it says | What to do |
|---|---|---|
| `src/core/Engine.cpp` (`run`, `drawPcValleyLogo`, `startUp`) | The start-up sequence shows a "PC VALLEY" logo, then the loading screen, then the CatEngine logo | Change the text, or remove the PCValley logo |
| `src/core/Engine.cpp` (`splashFrame`) | The loading screen prints "PCVALLEY" under the CatEngine name | Change the text |
| `src/core/Engine.cpp` (window title) | The window title is `PCValley <version>` | Change it to your game's name |
| `src/main.cpp` | Usage and `--version` text say `pcvalley` and `PCValley` | Change them |
| `src/core/CrashTrace.cpp` | Crash message says "PCValley crashed" | Change it |
| `src/platform/Platform.cpp` | Messages say "PCValley", and the `PCVALLEY_BACKEND` variable forces a backend for testing | Rename if you like |
| `src/platform/Win32.cpp` | The window class is `PCValleyWindow` | Rename it |
| `src/core/Settings.cpp`, `src/core/Engine.cpp` | Settings and saves live in `~/.pcvalley/` (Linux and macOS) | Change the folder name |
| `src/render/Art.cpp` (`marsSprite`) | The built-in art includes Mars, the valley's cat. Nothing in the engine uses him now | Move him to your game's assets, or delete `marsSprite` |

The CatEngine logo uses the engine's own black and white cat, `engine_cat`, built into `src/render/Art.cpp`,
so it doesn't depend on any game's art. The logo, `docs/engine-logo.png`, is made by
`tools/make-engine-logo.cpp`, which draws the same picture the start-up sequence shows. To change the cat, edit
`engineCatSprite()` in `Art.cpp`, or put an `engine_cat.png` in your game's `assets/sprites/` folder to replace it.

## 6. Licence

The engine is free software under the GNU Lesser General Public License, version 3 or later. You can
use it in a game under any licence, but changes to the engine itself must be released under the LGPL.
See the project's `LICENSE` and `COPYING` files. The large pixel font is generated from Noto Sans
Mono Bold, under the SIL Open Font License 1.1, which is in
[FONT-LICENSE-OFL.txt](FONT-LICENSE-OFL.txt).
