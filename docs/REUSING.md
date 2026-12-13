# Reusing CatEngine in another game

CatEngine is a small 2D engine: a window (X11, Wayland, Win32 or Cocoa), a 480x270 software canvas that is
scaled to the window, pixel-art sprites, a chiptune synth (PulseAudio, wave output or Core Audio), keyboard, mouse and gamepad input, saves and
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
    PV_BUILD_DATE="2026-01-01"
    PV_GAME_NAME="My Game")
```

### Name and save folder

| Definition | What it sets | Left out |
|---|---|---|
| `PV_GAME_NAME` | The window title, the loading screen, messages, `--version`, and `GAME_NAME` in scripts | `PCValley` |
| `PV_GAME_LOGO` | The text of the first start-up logo | The name in capitals |
| `PV_SAVE_FOLDER` | Where settings and saves go | The name in lowercase, letters and digits only (`mygame`) |

The save folder is a plain folder name or an absolute path:

| System | `PV_SAVE_FOLDER="mygame"` | Left out |
|---|---|---|
| Linux and macOS | `~/.mygame/` | `~/.` and the name in lowercase |
| Windows | `%APPDATA%\mygame\` | Next to the program |

Changing the name or the folder of a released game hides the saves players already have, so choose them early.
If you write your own `main()`, `EngineOptions` has `gameName`, `gameLogo` and `saveFolder`, which win over the
definitions.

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
    maps/*.png       optional: region maps, loaded with map_load
    mouse.png        optional: the game's own mouse icon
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
- **Mouse:** `mouse_x`, `mouse_y`, `mouse_inside`, `mouse_down`, `mouse_pressed`, `mouse_released`,
  `mouse_wheel`. See section 4.
- **Region maps:** `map_load`, `map_draw`, `map_zoom`, `map_region_at`, `map_color` and more. See section 4.
- **Sound:** `sfx_define` and `sfx_play` for short effects, and `music_define` and `music_play` for
  looping tracks. Both are synthesised, so there are no sound files to ship. `audio_set` turns
  music and sound on or off.
- **Settings and saves:** `setting_get`, `setting_set`, `settings_save`, `read_file`, `write_file`,
  `file_exists`, `list_saves`, `delete_save`.
- **Randomness:** `random` and `random_int` give the same numbers every time the game starts, which keeps tests
  repeatable. Call `random_seed()` in `init()` to make every run different, or `random_seed(n)` for a run you can
  repeat, such as a map seed. `true_random` and `true_random_int` ask the operating system for every number.
- **Other:** `time_now`, `platform_name`, `quit`.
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

## 4. The mouse and region maps

To give the game its own mouse icon, save it as `assets/mouse.png`. The engine then hides the system's pointer over
the window and draws this one instead, also on the start-up screens. The top left pixel is the one that points, so
start the arrow's tip there. The icon is scaled with `ZOOM` like the rest of the art: 12 to 16 pixels is a usual size.
Without the file, the game has the system's pointer.

A region map is a picture where every region (a country, a province) is painted in one flat colour of its own.
See-through pixels belong to no region, which suits the sea. Save it as `assets/maps/world.png`, without smoothing:
every extra shade at an edge would become a region of its own.

A region's id is its colour in the file as six hex digits, such as `"c81e1e"`. It stays the same when you recolour
the region. This is a complete `main.va`: drag to move the map, turn the wheel to zoom, click a region or a border
to paint it.

```
// A map you can drag, zoom and click. Clicking a region paints it, clicking a border paints the border.
let NAMES = {}
let UI = {from: nil, dragged: false, selected: nil, info: "CLICK A REGION OR A BORDER"}

fn init() {
  random_seed()
  map_load("world")
  map_borders("world", rgb(25, 25, 35), 2)
  for id in map_regions("world") { NAMES[id] = "LAND " + id }
}

fn update(dt) {
  if mouse_wheel() != 0 { map_zoom("world", pow(1.25, mouse_wheel()), mouse_x(), mouse_y()) }

  if mouse_pressed("left") {
    UI.from = [mouse_x(), mouse_y()]
    UI.dragged = false
  }
  if mouse_down("left") && UI.from != nil {
    let dx = mouse_x() - UI.from[0]
    let dy = mouse_y() - UI.from[1]
    // A hand shakes a little during a click, so it only counts as a drag after a few pixels.
    if UI.dragged || abs(dx) + abs(dy) > 6 {
      map_pan("world", dx, dy)
      UI.from = [mouse_x(), mouse_y()]
      UI.dragged = true
    }
  }
  if mouse_released("left") && !UI.dragged { click(mouse_x(), mouse_y()) }
}

fn click(x, y) {
  let border = map_border_at("world", x, y)
  if border != nil {
    map_border("world", border[0], border[1], rgb(255, 60, 60))
    UI.info = "BORDER"
    return
  }
  if UI.selected != nil { map_outline("world", UI.selected, nil) }
  UI.selected = map_region_at("world", x, y)
  if UI.selected == nil { return }
  map_color("world", UI.selected, rgb(random_int(60, 230), random_int(60, 230), random_int(60, 230)))
  map_outline("world", UI.selected, rgb(255, 255, 255))
  UI.info = NAMES[UI.selected]
}

fn draw() {
  clear(rgb(40, 70, 120))
  map_view("world", 0, 0, SCREEN_W, SCREEN_H)
  map_draw("world")
  if UI.selected != nil {
    let region = map_region("world", UI.selected)
    let at = map_to_screen("world", region.x, region.y)
    draw_text(NAMES[UI.selected], at[0] - text_width(NAMES[UI.selected], ZOOM) / 2, at[1], rgb(255, 255, 255), ZOOM)
  }
  draw_text(UI.info, 6 * ZOOM, 6 * ZOOM, rgb(255, 220, 120), ZOOM)
}
```

Borders are drawn at the same width at every zoom. `map_borders` sets all of them, `map_border` sets the one between
two regions, and `map_outline` draws around one region, over its borders. The map can't be dragged out of its view,
and zooms from "all of it" up to 64 screen pixels a map pixel. It is only drawn again when something changes.

All the calls are in [VALANG.md](VALANG.md).

## 5. Test it without a window

Run the game headless to test scripts, or to take screenshots for review:

```sh
./mygame --headless --frames 600 --keys "e*5,right*60" --screenshot frame.png
```

`--keys` takes a schedule: `key*N` holds a key for N frames. Consecutive identical entries count as
one press, so put a different key between them, as the tests in this repository do.

`--mouse` is a second schedule that runs beside it: `X:Y`, then any of `+left`, `+middle`, `+right` and `+wheel1`
(or `+wheel-1`), then `*N` frames. This moves the pointer, clicks, and zooms in by two notches:

```sh
./mygame --headless --frames 60 --mouse "100:80*5,100:80+left,100:80,100:80+wheel2" --screenshot frame.png
```

## 6. Things still named PCValley

The engine was written for PCValley first. The name and the save folder are settings now (section 1), but these
are left:

| Where | What it says | What to do |
|---|---|---|
| `src/platform/Platform.cpp`, `src/platform/Gamepad.cpp` | The variables `PCVALLEY_BACKEND` and `PCVALLEY_JOYSTICK`, which are only for testing | Rename if you like |
| `src/render/Art.cpp` (`marsSprite`) | The built-in art includes Mars, the valley's cat. Nothing in the engine uses him now | Move him to your game's assets, or delete `marsSprite` |

The CatEngine logo uses the engine's own black and white cat, `engine_cat`, built into `src/render/Art.cpp`,
so it doesn't depend on any game's art. The logo, `docs/engine-logo.png`, is made by
`tools/make-engine-logo.cpp`, which draws the same picture the start-up sequence shows. To change the cat, edit
`engineCatSprite()` in `Art.cpp`, or put an `engine_cat.png` in your game's `assets/sprites/` folder to replace it.

## 7. Licence

The engine is free software under the GNU Lesser General Public License, version 3 or later. You can
use it in a game under any licence, but changes to the engine itself must be released under the LGPL.
See the project's `LICENSE` and `COPYING` files. The large pixel font is generated from Noto Sans
Mono Bold, under the SIL Open Font License 1.1, which is in
[FONT-LICENSE-OFL.txt](FONT-LICENSE-OFL.txt).
