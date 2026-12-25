# Reusing CatEngine in another game

CatEngine is a small 2D engine in C++ for pixel-art games. Your game is a folder of scripts and pictures. The scripts
are written in VaLang, a small language the engine runs.

| You get | Section |
|---|---|
| A window on Linux (X11 and Wayland), Windows and macOS | [1](#1-put-the-engine-next-to-your-game) |
| An Android app, with an on-screen gamepad (experimental) | [1](#android) |
| Your own game name, logo text and save folder | [1](#name-and-save-folder) |
| Your own icon in the taskbar | [1](#icon) |
| Sharp pixel art at any window size, sprites, two fonts with Latin, Cyrillic and Baltic letters | [3](#3-drawing) |
| Keyboard and gamepad, with keys the player can change | [4](#4-keyboard-and-gamepad) |
| Mouse, with your own mouse icon | [5](#5-mouse) |
| Maps with clickable, recolourable regions and borders that can be dragged and zoomed | [6](#6-region-maps) |
| Chiptune music and sound effects, without sound files | [7](#7-sound) |
| Saves and settings | [8](#8-saves-and-settings) |
| Achievements | [9](#9-achievements) |
| Repeatable or real randomness | [10](#10-randomness-and-time) |
| Runs without a window, for tests and screenshots | [11](#11-launch-options-and-testing) |

This guide shows how to use each part. [VALANG.md](VALANG.md) is the reference: the language, and every function the
engine gives your scripts. File paths here are relative to this repository, unless they start with `engine/`, which is
the folder a game puts this repository in.

## 1. Put the engine next to your game

Put this repository in a folder called `engine/` in your project, by copying it or as a git submodule:

```sh
git submodule add https://github.com/PCValley/CatEngine.git engine
```

Your project's `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.16)
project(MyGame LANGUAGES C CXX)

# The macOS window is written in Objective-C++.
if(APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_subdirectory(engine)   # builds the library `catengine`

add_executable(mygame engine/src/main.cpp)
target_link_libraries(mygame PRIVATE catengine)

# These go after add_subdirectory(), because the engine's target must exist first.
target_compile_definitions(catengine PUBLIC
    PV_GAME_NAME="My Game"
    PV_SAVE_FOLDER="mygame"
    PV_VERSION="1.0.0"
    PV_GAME_BUILD="1"
    PV_BUILD_DATE="2026-01-01")
```

Then build and run it:

```sh
cmake -S . -B build
cmake --build build
./build/mygame
```

`src/main.cpp` is the launcher: it reads the launch options and runs `pv::Engine`. It works for any game as it is. You
can also write your own `main()` that fills in `pv::EngineOptions` and calls `pv::Engine(options).run()`.

libpng is optional, and not used on macOS. Without it the engine reads PNG files itself, which covers everything but interlaced and 16-bit
ones.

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
`EngineOptions` has the same settings as `gameName`, `gameLogo` and `saveFolder`, which win over the definitions.

### Icon

Each system takes the taskbar icon from a different place:

| System | Where the icon comes from |
|---|---|
| Linux, X11 | `assets/sprites/icon.png` in your game folder. 256x256 is a good size |
| Linux, Wayland | The game's `.desktop` file. Name the file after the game name in lowercase, letters and digits only: `mygame.desktop` for "My Game" |
| Windows | Icon number 1 inside the `.exe` |
| macOS | The `.icns` file of the `.app` |

For Windows, put an `.ico` file and a one-line `mygame.rc` in your project, and add it to the program:

```
1 ICON "mygame.ico"
```

```cmake
if(WIN32)
    enable_language(RC)
    target_sources(mygame PRIVATE mygame.rc)
endif()
```

On macOS, build the program as a bundle (`MACOSX_BUNDLE`) with the `.icns` file and your `game` folder in
`Contents/Resources`. PCValley does all of this, and can be copied from: see its
[`CMakeLists.txt`](https://github.com/PCValley/PCValley/blob/main/CMakeLists.txt) and
[`packaging/`](https://github.com/PCValley/PCValley/tree/main/packaging).

### Android

Android support is experimental. On Android the game is a shared library that a native activity loads, so the program is
made from another file:

```cmake
if(ANDROID)
    add_library(mygame SHARED engine/src/main_android.cpp)
else()
    add_executable(mygame engine/src/main.cpp)
endif()
```

Copy PCValley's [`packaging/android/`](https://github.com/PCValley/PCValley/tree/main/packaging/android) (the manifest,
the icon, and a small Java activity that hides the system bars) and its
[`tools/package-android.sh`](https://github.com/PCValley/PCValley/blob/main/tools/package-android.sh), which builds and
signs the `.apk` without Gradle. Then change the package name `io.github.pcvalley`, the label and the library name in
the manifest, the activity and the script. The script also puts your `game` folder in the package; the app copies it to
its own storage the first time it starts, and again after an update.

- Settings and saves go to the app's own storage, whatever `PV_SAVE_FOLDER` says.
- A phone may close the app at any time once the player leaves it, so save in `leave()` (section 2).
- Keep the signing key safe. Android refuses an update that is signed with a different key.

### Versions

`PV_VERSION`, `PV_GAME_BUILD` and `PV_BUILD_DATE` reach your scripts as `GAME_VERSION`, `GAME_BUILD` and `BUILD_DATE`,
for an About screen. `ENGINE_VERSION` and `ENGINE_BUILD` are the engine's own. For a developer build, also define
`PV_DEV_BUILD=1`: the window title says "(dev)" and `DEV_BUILD` is true in scripts.

## 2. Make the game folder

The engine looks for a folder called `game` next to the program or one level up, in `Contents/Resources` of a macOS
`.app`, or the one given with `--game`:

```
game/
  scripts/
    main.va          the entry point (required)
    ...              your other scripts, loaded with `import "file.va"`
  assets/
    sprites/*.png    optional: your sprites, used by file name
    sprites/mouse.png    optional: your own mouse icon (section 5)
    sprites/icon.png     optional: the window's icon on Linux (section 1)
    maps/*.png       optional: region maps (section 6)
```

The engine calls these functions in `main.va`. Leave out any you don't need:

| Function | When |
|---|---|
| `init()` | once, after the scripts load |
| `update(dt)` | 60 times a second, `dt` in seconds. Game logic and input go here |
| `draw()` | once per frame. Only drawing goes here |
| `intro_sound()` | when the CatEngine logo appears at start-up |
| `leave()` | on Android, when the player leaves the app. Save here, because the app may not come back |

A first `main.va`:

```
let P = {x: 100, y: 100}

fn update(dt) {
  if key_down("left") { P.x -= 120 * dt }
  if key_down("right") { P.x += 120 * dt }
  if key_pressed("esc") { quit() }
}

fn draw() {
  clear(rgb(30, 40, 60))
  fill_rect(P.x * ZOOM, P.y * ZOOM, 16 * ZOOM, 16 * ZOOM, rgb(255, 220, 120))
  draw_text("HELLO", 8 * ZOOM, 8 * ZOOM, rgb(255, 255, 255), ZOOM)
}
```

A mistake in a script stops the game and shows the message with its file and line.

At start-up the window shows your game's logo, a loading screen if `init` is slow, then the CatEngine logo. Any key
skips a logo.

## 3. Drawing

`SCREEN_W` and `SCREEN_H` are the window's size in pixels, and change when the player resizes it. Games are designed for
480x270, and `ZOOM` is the largest whole number that design fits the window at. Multiply positions and sizes by `ZOOM`,
and pass it as the scale of sprites and text, as above. That keeps the art sharp at every size.

- **Shapes:** `clear`, `fill_rect`, `stroke_rect`. Colours come from `rgb(r, g, b)` or `rgba(r, g, b, a)`.
- **Sprites:** `draw_sprite(name, x, y, flip, scale, turns)` draws `assets/sprites/<name>.png`. Everything after `y` can
  be left out. `turns` is the number of quarter turns clockwise. `sprite_size(name)` returns `[w, h]`.
- **Text:** `draw_text(text, x, y, color, scale)` and `text_width(text, scale)`. `font_set("large")` switches to the
  larger font and `font_set("classic")` back. `font_large()` tells which one is in use.

The engine has built-in sprites, drawn by `src/render/Art.cpp`. A PNG with the same name replaces one. To write them all
out as files you can edit:

```sh
./mygame --export-sprites game/assets/sprites
```

This overwrites files with the same names. A sprite that doesn't exist is drawn as a magenta and black checkerboard, and
the terminal names it. A PNG that can't be read is reported there too.

## 4. Keyboard and gamepad

`key_pressed(name)` is true in the update where a key went down, and `key_down(name)` as long as it is held.

These keys are *actions*, which the player can move to another key: `up`, `down`, `left`, `right`, `e`, `esc`, `f5`,
`q`, `r`, `l`. Your scripts keep asking for the action. `key_bind("e", "k")` makes K do what E does, `key_binding("e")`
returns the key in use, and `key_capture()` returns the next key pressed, for a "press a key" screen. Save the choices
with the settings (section 8) and bind them again in `init`. To add an action, add it to `Input::binds` in
`src/platform/Platform.h`.

Holding a direction on a gamepad (the D-pad or the left stick) presses it again and again, so lists scroll: after 24
updates (0.4 seconds), then every 5 (12 times a second). `pad_repeat(delay, every)` changes that, in updates, and
`pad_repeat(0, 1)` turns it off.

The other keys have fixed names: the letters and digits, `space`, `tab`, `enter` and `f6`. F11 always switches
fullscreen.

A gamepad works without any code, because its buttons are actions too:

| Button | Action |
|---|---|
| Left stick and D-pad | `up`, `down`, `left`, `right` |
| A | `e` |
| B and Start | `esc` |
| X | `r` |
| Y | `f5` |
| LB | `q` |
| RB | `l` |

Text can name the right button for the player. `draw_text("{E}: OPEN  {ESC}: BACK", ...)` shows the player's keys, or
the gamepad's button pictures when they use one. The tokens are `{E}`, `{ESC}`, `{F5}`, `{Q}`, `{R}`, `{DPAD}`,
`{DPAD_V}` and `{DPAD_H}`. A label after a bar replaces the keyboard's word, for translations: `{DPAD_V|HAUT/BAS}`.

On Android, a gamepad is drawn over the game: the D-pad on the left, and A, B, X, Y, LB and Start on the right. It holds
the same buttons, so it needs no code either. It hides while the player uses a real gamepad or a keyboard. Android's
Back is `esc`.

A game can handle fingers itself. After `touch_screen(true)` there is no on-screen gamepad, and a finger is the mouse's
left button (section 5). With `touch_stick(true)` as well, the engine draws a joystick in the bottom left corner. One
finger steers it while another can still tap. `stick_x()` and `stick_y()` say where it is pushed, from -1 to 1. When a button on the screen is tapped, `key_press("e")` makes the rest of that update act as if E was
pressed. `touch_active()` is false while the player uses a gamepad or a keyboard, so the game can show its key hints
then. PCValley's [`touch.va`](https://github.com/PCValley/PCValley/blob/main/game/scripts/touch.va) does all of this.

## 5. Mouse

| Function | What it gives |
|---|---|
| `mouse_x()`, `mouse_y()` | the position in screen pixels, like `SCREEN_W` |
| `mouse_inside()` | true while the pointer is over the window |
| `mouse_pressed(button)`, `mouse_released(button)` | true in the update where the button went down or up |
| `mouse_down(button)` | true as long as it is held |
| `mouse_wheel()` | notches turned since the last update. Up is positive, and a touchpad gives fractions |

Buttons are `"left"`, `"middle"` and `"right"`. Read presses and the wheel in `update`, not in `draw`. A button to click:

```
let B = {x: 180, y: 120, w: 120, h: 20, clicks: 0}

fn over(b) {
  return mouse_x() >= b.x * ZOOM && mouse_x() < (b.x + b.w) * ZOOM && mouse_y() >= b.y * ZOOM && mouse_y() < (b.y + b.h) * ZOOM
}

fn update(dt) {
  if mouse_pressed("left") && over(B) { B.clicks += 1 }
}

fn draw() {
  clear(rgb(30, 40, 60))
  let color = rgb(70, 90, 140)
  if over(B) { color = rgb(100, 125, 190) }
  fill_rect(B.x * ZOOM, B.y * ZOOM, B.w * ZOOM, B.h * ZOOM, color)
  draw_text("CLICKED " + str(B.clicks), (B.x + 8) * ZOOM, (B.y + 6) * ZOOM, rgb(255, 255, 255), ZOOM)
}
```

### Your own mouse icon

Save it as `assets/sprites/mouse.png`. The engine then hides the system's pointer over the window and draws yours
instead, also on the start-up screens. No script is needed. The top left pixel is the one that points, so start the tip
there. The icon is scaled with `ZOOM` like the rest of the art: 12 to 16 pixels is a usual size. Without the file, the
game has the system's pointer.

## 6. Region maps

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

- **Borders** are drawn at the same width at every zoom. `map_borders` sets all of them, `map_border` sets the one
  between two regions, and `map_outline` draws around one region, over its borders.
- **The view** is the whole screen until you set it with `map_view`. The map can't be dragged out of it, and zooms from
  "all of it" up to 64 screen pixels a map pixel. `map_fit` shows all of it again, and `map_center` looks at one place.
- **About a region:** `map_region(map, id)` gives its size, its neighbours, and a place for a label.
- **Speed:** the map is only drawn again when something changes, so a map that stands still costs almost nothing.

## 7. Sound

All sound is made by the engine's synth, so there are no sound files. Define it once in `init`, then play it by name:

```
fn init() {
  // Tones: [wave, from Hz, to Hz, seconds, volume, delay]. Waves: 0 square, 1 triangle, 2 noise.
  sfx_define("coin", [[0, 988, 988, 0.08, 0.5], [0, 1319, 1319, 0.2, 0.5, 0.08]])
  // Voices: [wave, volume, steps]. A step is a sixteenth note: a note, "-" for a rest, "x" for a noise hit, or "~" to
  // hold the note before it.
  music_define("theme", 100, [
    [1, 0.3, ["C4", "-", "E4", "-", "G4", "-", "E4", "-"]],
    [1, 0.3, ["C3", "-", "-", "-", "G2", "-", "-", "-"]],
  ])
  music_play("theme")
}

fn update(dt) {
  if key_pressed("e") { sfx_play("coin") }
}
```

A note on its own is short: it fades over its sixteenth. Follow it with `"~"` steps to hold it, and it fades out
over all of them, so a last note can ring out: `["C5", "~", "~", "~"]` is a quarter note.

Music loops. Playing the track that is already on changes nothing, so you can call `music_play` in every update, and
`music_play("")` stops it. A jingle that should play to its end, such as the music for a logo, is defined with `once`
true: `music_define("jingle", 180, voices, true)`. It plays one pass, and a track asked for meanwhile starts when it
ends. `audio_set(music, sound)` turns each on or off, and `audio_active()` tells whether sound can be
heard at all. A tone can have four more numbers, for voices such as a meow: vibrato speed, vibrato depth, breath, and the
centre of a vowel-like filter in Hz.

## 8. Saves and settings

**Saves** are text files in the `saves` folder of your save folder. What is in them is up to you:

```
write_file("save.txt", "money=" + str(money) + "\nday=" + str(day))

let text = read_file("save.txt")     // nil if there is no such file
if text != nil {
  for line in split(text, "\n") {
    let pair = split(line, "=")
    if pair[0] == "money" { money = num(pair[1]) }
  }
}
```

`list_saves()` returns the names of the `.txt` files, newest first. `file_exists(name)` and `delete_save(name)` do what
they say. Scripts can't reach files outside this folder.

**Settings** are one set of texts for the whole game, apart from the saves:

```
setting_set("music", "off")
settings_save()                       // writes them to disk
let music = setting_get("music", "on")   // "on" if it was never set
```

`backend` is the one setting the engine reads itself: `"auto"`, `"x11"` or `"wayland"` on Linux, from the next start.

**First launch:** `first_launch_pending()` is true until you call `mark_first_launch_done()`, for a screen that should
come up once, such as choosing a language.

## 9. Achievements

The engine counts and unlocks them. Your game gives the names, icons and screens.

```
fn init() {
  ach_define("rich", "coins", 100)        // unlocks when the counter "coins" reaches 100
}

fn update(dt) {
  if key_pressed("e") { ach_add("coins", 1) }
  for id in ach_check() { print("unlocked " + id) }   // the ones unlocked just now: show a banner
}
```

`ach_set(counter, value)` sets a counter, and `ach_get`, `ach_has(id)` and `ach_count()` read them back. Each save should
keep its own achievements:

- **Saving:** put `ach_unlocked_text()` and `ach_counters_text()` in your save file.
- **Loading:** call `ach_reset()`, then `ach_load_unlocked(text)` and `ach_load_counters(text)`.
- **New game:** call `ach_reset()`.

## 10. Randomness and time

`random()` gives a number from 0 up to 1, and `random_int(1, 6)` a whole number from 1 to 6. **They give the same numbers
every time the game starts**, which keeps tests repeatable. Choose what your game needs, in `init`:

| Call | Result |
|---|---|
| `random_seed()` | different numbers every run |
| `random_seed(1234)` | the same numbers for the same seed, such as a world the player can share |
| `true_random()`, `true_random_int(lo, hi)` | every number comes from the operating system, and no seed affects it |

`time_now()` is the number of seconds the game has run. `local_date()` is today's date on the device as `[year, month, day]`, for seasonal things; `--date YYYY-MM-DD` pretends another day, to test them. `platform_name()` is `"windows"`, `"macos"`,
`"ps4"`, `"android"` or `"linux"`.

### Downloading

On the PS4, a game can download a small text file, such as a list of versions. Call `web_get(url)` once per update
until it stops returning `nil`: the first call starts the download on its own thread, and later calls return the text,
or `false` if it failed (`web_error(url)` says why). Each address is downloaded once per run. HTTPS certificates aren't
checked, because the PS4's own list of authorities is old, so don't run what you download. On other systems
`web_supported()` is false and `web_get` returns `false` straight away.

## 11. Launch options and testing

| Option | What it does |
|---|---|
| `--game DIR` | uses another game folder |
| `--scale N`, `--size WxH` | the window's size: N times 480x270, or exact pixels |
| `--fullscreen` | starts in fullscreen |
| `--export-sprites DIR` | writes every sprite as a PNG and stops |
| `--version`, `--help` | |
| `--headless` | runs without a window or start-up logos, as fast as it can |
| `--frames N` | headless: how many frames to run |
| `--keys SPEC`, `--mouse SPEC` | headless: what is pressed, and when |
| `--screenshot FILE` | writes the last frame to a PNG |
| `--date YYYY-MM-DD` | pretends today is this date, so `local_date()` returns it |

Headless runs are for testing scripts, and for screenshots:

```sh
./mygame --headless --frames 600 --keys "e*5,right*60" --screenshot frame.png
```

`--keys` takes a schedule: `key*N` holds a key for N frames. Consecutive identical entries count as one press, so put a
different key between them. The program ends with exit code 1 if a script failed, which makes this a useful check in CI.

`--mouse` is a second schedule that runs beside it: `X:Y`, then any of `+left`, `+middle`, `+right` and `+wheel1`
(or `+wheel-1`), then `*N` frames. This moves the pointer, clicks, and zooms in by two notches:

```sh
./mygame --headless --frames 60 --mouse "100:80*5,100:80+left,100:80,100:80+wheel2" --screenshot frame.png
```

With `--touch`, the left button is a finger on a touchscreen, and `+finger300:200` is a second one:

```sh
./mygame --headless --touch --frames 60 --mouse "100:200+left*3,130:200+left*20" --screenshot frame.png
```

A debug build (`-DCMAKE_BUILD_TYPE=Debug`) prints a stack trace if the engine itself crashes, on Linux and macOS.

## 12. Things still named PCValley

The engine was written for PCValley first. The name and the save folder are settings now, but these are left:

| Where | What it says | What to do |
|---|---|---|
| `src/platform/Platform.cpp`, `src/platform/Gamepad.cpp` | The variables `PCVALLEY_BACKEND` and `PCVALLEY_JOYSTICK`, which are only for testing | Rename if you like |
| `src/render/Art.cpp` | The built-in sprites are PCValley's: Mars the cat, the shop, the valley, the cave | Leave them, or delete the ones you don't use |

The CatEngine logo uses the engine's own black and white cat, `engine_cat`, built into `src/render/Art.cpp`,
so it doesn't depend on any game's art. The logo, `docs/engine-logo.png`, is made by
`tools/make-engine-logo.cpp`, which draws the same picture the start-up sequence shows. To change the cat, edit
`engineCatSprite()` in `Art.cpp`, or put an `engine_cat.png` in your game's `assets/sprites/` folder to replace it.

## 13. Licence

The engine is free software under the GNU Lesser General Public License, version 3 or later. You can
use it in a game under any licence, but changes to the engine itself must be released under the LGPL.
See the project's `LICENSE` and `COPYING` files. The large pixel font is generated from Noto Sans
Mono Bold, under the SIL Open Font License 1.1, which is in
[FONT-LICENSE-OFL.txt](FONT-LICENSE-OFL.txt).
