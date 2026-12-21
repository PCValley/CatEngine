# CatEngine

CatEngine is a small 2D engine in C++ for pixel-art games. It draws to a 480x270 software canvas that is
scaled to the window with whole-number zoom, so the art stays sharp. Game logic is written in VaLang, a
small scripting language that the engine runs for you. Saves, settings, sound and input are built in.

- **Window and input:** X11, Wayland, Win32 (Windows) and Cocoa (macOS). Keyboard, mouse and gamepad. Gamepad input
  is read through the Linux joystick interface, XInput on Windows and the Game Controller framework on macOS.
- **PS4 (experimental):** the screen, controller and sound of a PS4 with homebrew enabled, built with the OpenOrbis
  toolchain through [`cmake/ps4-openorbis.cmake`](cmake/ps4-openorbis.cmake).
- **Android (experimental):** the screen, sound, controllers and keyboard, with an on-screen gamepad for touch. Built
  with the NDK as a native activity, for Android 8 and later.
- **Sound:** a chiptune synthesiser that makes music and effects from data, with no sound files. Output
  through PulseAudio, Windows wave output, Core Audio, AAudio (Android) and the PS4's audio output.
- **Art:** built-in procedural sprites, with PNG overrides from the game's `assets/sprites/` folder.
- **Text:** a classic 5x7 font and a large 8x11 font, both with Latin, Cyrillic and Baltic letters.
- **Region maps:** a picture becomes a map with clickable, recolourable regions and borders that can be dragged and
  zoomed.
- **Headless mode:** runs the game without a window, for tests and screenshots.

This repository is the engine only. A game lives in its own repository and puts this one in a folder called
`engine/`, either as a copy or as a git submodule. [PCValley](https://github.com/PCValley/PCValley) is the game
this engine was written for.

## Building the library

You need CMake 3.16 or newer and a C++17 compiler. On Linux, the X11 and libpng development packages give
windows and PNG sprites; PulseAudio, Wayland and xkbcommon are optional. macOS needs nothing
besides the Xcode command line tools.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

This builds the static library `catengine`. The program that runs a game, the launcher in `src/main.cpp`, is
built by the game.

## Using CatEngine in a game

See [docs/REUSING.md](docs/REUSING.md). It covers the CMake setup, the folder layout a game needs, the
functions a game defines (`init`, `update`, `draw`), the host functions VaLang gets, headless testing, and the
parts of the engine that still say PCValley and need changing for another game.

## Layout

| Folder | What is in it |
|---|---|
| `src/core` | The main loop, start-up sequence, settings, saves and crash trace |
| `src/platform` | Windows and input for each system: X11, Wayland, Win32, Cocoa, PS4, Android, gamepads (also on-screen) and headless |
| `src/render` | The canvas, the fonts, the procedural art, region maps and PNG loading |
| `src/audio` | The synthesiser and the audio output for each system |
| `src/script` | VaLang, the scripting language, and the host functions it calls |
| `docs` | The reuse guide, the VaLang reference, the engine logo and the font licence |
| `protocols` | `xdg-shell.xml`, which Wayland builds use (MIT licensed, see its header) |
| `tools` | `make-large-font.py` regenerates the large font, `make-engine-logo.cpp` draws the engine logo |

## Licence

CatEngine is free software under the GNU Lesser General Public License, version 3 or later. You can use it in a
game under any licence. Changes to the engine itself must be released under the LGPL. See [LICENSE](LICENSE)
(the LGPL) and [COPYING](COPYING) (the GPL it refers to).

The large font is generated from Noto Sans Mono Bold, under the SIL Open Font License 1.1
([docs/FONT-LICENSE-OFL.txt](docs/FONT-LICENSE-OFL.txt)). `protocols/xdg-shell.xml` is MIT licensed.
