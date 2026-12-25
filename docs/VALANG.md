# VaLang reference

VaLang is the scripting language CatEngine games are written in. It is dynamically
typed, has C-like syntax, and is interpreted by the engine in `src/script/`.

## Values

| Type     | Examples                         |
|----------|----------------------------------|
| nil      | `nil`                            |
| bool     | `true`, `false`                  |
| number   | `3`, `1.5`, `0xFF8800` (hex)     |
| string   | `"hello\n"` (escapes: `\n \t \" \\`) |
| array    | `[1, 2, 3]`                      |
| map      | `{name: "pc", "price": 900}`     |
| function | `fn add(a, b) { return a + b }`  |

Truthiness: `nil`, `false`, `0` and `""` are false; everything else is true.

## Statements

```
let x = 5                       // declare (inside a block, it is local to that block)
x = 6    x += 1    x -= 1    x *= 2    x /= 2
if cond { ... } else if cond { ... } else { ... }
while cond { ... }
for i in 0..10 { ... }          // 0 to 9, end is exclusive
for item in array { ... }
for key in map { ... }          // keys, sorted
fn name(a, b) { return a + b }  // functions are global; defined at the top level
return value                    // or plain `return`
break    continue
import "other.va"               // runs other.va once into the same global scope
```

Functions can be passed around as values: `menu_open("Title", items, on_pick)`.
There are no closures. A function sees globals and its own parameters and locals.

## Expressions

- Arithmetic: `+ - * / %`. `+` also concatenates when either side is a string.
- Comparison: `== != < <= > >=`. Strings compare by text.
- Logic: `&& || !` (short-circuit).
- Access: `arr[i]`, `map["key"]`, `map.key`, `f(args)`, `"str"[i]` (one character).
- Missing map keys read as `nil`. Out-of-range array indexes are errors.

Assignment targets: a name, `arr[i]` or `map.key` / `map["key"]`.

## Comments

`// to end of line`

## Built-in functions

| Function                     | Result                                    |
|------------------------------|-------------------------------------------|
| `len(x)`                     | length of a string, array or map          |
| `push(arr, v)`               | appends `v`                               |
| `pop(arr)`                   | removes and returns the last item         |
| `remove_at(arr, i)`          | removes item `i`                          |
| `has(map, key)`              | true if the key exists                    |
| `del(map, key)`              | removes the key                           |
| `keys(map)`                  | sorted array of key strings               |
| `split(s, sep)`              | array of parts                            |
| `str(v)`                     | text form of any value                    |
| `num(s)`                     | number parsed from a string, or `nil`     |
| `type(v)`                    | `"nil"`, `"bool"`, `"number"`, `"string"`, `"array"`, `"map"`, `"function"`, `"native"` |
| `print(...)`                 | writes to the console                     |
| `floor ceil abs sqrt sin cos`| math on one number                        |
| `min max pow`                | math on two numbers                       |
| `clamp(x, lo, hi)`           | `x` limited to the range                  |

## Host API (engine functions)

Defined in `src/script/Host.cpp`. Colors are packed numbers from `rgb`/`rgba`. [REUSING.md](REUSING.md) shows how to use
each group, with examples.

- Drawing: `clear(color)`, `fill_rect(x, y, w, h, color)`, `stroke_rect(x, y, w, h, color)`,
  `draw_sprite(name, x, y [, flipX [, scale [, turns]]])` (quarter turns clockwise), `sprite_size(name)` (`[w, h]`),
  `draw_text(text, x, y, color [, scale])`, `text_width(text [, scale])`, `font_set("classic" or "large")`,
  `font_large()`
- Color: `rgb(r, g, b)`, `rgba(r, g, b, a)`
- Input: `key_down(name)` (held), `key_pressed(name)` (went down since the last update). Names are actions (`"e"`, `"esc"`, `"up"`, ...), not physical keys. `key_binding(action)` gives the physical key an action uses, `key_bind(action, key)` changes it, and `key_capture()` returns the next physical key pressed (or `nil`), for rebinding. `pad_repeat(delay, every)` sets how a held gamepad direction repeats, in updates (`0` delay turns it off; the default is `24, 5`).
  Names: `a`–`z`, `0`–`9`, `up down left right space tab esc enter f5 f6`. The ones that can be rebound are
  `up down left right e esc f5 q r l`.
- Mouse: `mouse_x()`, `mouse_y()` in screen pixels, `mouse_inside()` (over the window), `mouse_down(button)` (held),
  `mouse_pressed(button)` and `mouse_released(button)` (since the last update), `mouse_wheel()` (notches since the last
  update, up is positive, a touchpad gives fractions). Buttons are `"left"`, `"middle"` and `"right"`. Read presses
  and the wheel in `update`, not in `draw`.
- Random and time: `random()` in [0, 1), `random_int(lo, hi)` inclusive, `time_now()`, `local_date()` (today as `[year, month, day]`; `--date YYYY-MM-DD` pretends another day).
  These repeat the same numbers every run until you call `random_seed()` (different every run) or `random_seed(n)`
  (repeats for the same `n`). `true_random()` and `true_random_int(lo, hi)` take every number from the operating system.
- Region maps: see the table below.
- Sound: `sfx_define(name, tones)`, `sfx_play(name)`, `music_define(name, bpm, voices [, once])`, `music_play(name)`
  (`""` stops it), `audio_set(music, sound)` (on or off), `audio_active()`. A track defined with `once` true plays one
  pass, and a track asked for meanwhile starts when it ends, so a jingle is never cut off. In a voice's steps, `"-"` is a rest and
  `"~"` holds the note before it, which then fades out over all its steps.
  A tone is `[wave, from Hz, to Hz, seconds, volume [, delay [, vibrato speed, vibrato depth, breath, formant]]]`, a
  voice is `[wave, volume, steps]`. Waves: 0 square, 1 triangle, 2 noise.
- Files (relative to the `saves/` folder only): `read_file(name)` (string or nil),
  `write_file(name, text)` (bool), `file_exists(name)`, `list_saves()` (`.txt` names, newest first), `delete_save(name)`
- Touchscreen: `touch_active()` (the last input was a finger), `touch_screen(on)` (fingers touch the game instead of an
  on-screen gamepad), `touch_stick(on)` (shows a joystick in the bottom left corner), `stick_x()` and `stick_y()` (-1 to
  1), `safe_left()` and `safe_right()` (pixels a camera may cover)
- `key_press(name)`: `key_pressed(name)` is true for the rest of this update, for buttons that are tapped or clicked
- Downloading (the PS4 only for now): `web_supported()`, `web_get(url)` (starts a download on its own thread and
  returns `nil` until it's done, then the text, or `false` if it failed), `web_error(url)` (why it failed). Each address
  is downloaded once per run, and files over 1 MB are refused.
- Settings: `setting_get(name, fallback)`, `setting_set(name, text)`, `settings_save()`, `first_launch_pending()`,
  `mark_first_launch_done()`
- Achievements: `ach_define(id, counter, need)`, `ach_set(counter, n)`, `ach_add(counter, n)`, `ach_get(counter)`,
  `ach_has(id)`, `ach_count()`, `ach_check()` (the ids unlocked by this call), `ach_reset()`, `ach_unlocked_text()`,
  `ach_counters_text()`, `ach_load_unlocked(text)`, `ach_load_counters(text)`
- `platform_name()` is `"windows"`, `"macos"`, `"ps4"`, `"android"` or `"linux"`.
- `quit()` closes the game after the current frame.
- Globals: `SCREEN_W` and `SCREEN_H` (the window in pixels), `ZOOM` (the whole-number scale for art and text),
  `GAME_NAME`, `VERSION` (also `GAME_VERSION`), `GAME_BUILD`, `BUILD_DATE`, `ENGINE_VERSION`, `ENGINE_BUILD`,
  `DEV_BUILD` (bool).

### Region maps

`map` is the name given to `map_load`, and `id` is a region's colour in the picture, such as `"c81e1e"`. Screen
positions are in the same pixels as the mouse. [REUSING.md](REUSING.md) has a complete example.

| Function | What it does |
|---|---|
| `map_load(map)` | reads `assets/maps/<map>.png`, returns the number of regions |
| `map_view(map, x, y, w, h)` | the part of the screen it is drawn in (the whole screen at first) |
| `map_draw(map)` | draws it |
| `map_zoom(map [, factor [, x, y]])` | zooms around a screen point, or the middle. Returns the zoom, in screen pixels per map pixel |
| `map_pan(map, dx, dy)` | moves it by screen pixels |
| `map_center(map, x, y [, zoom])` | looks at a map pixel |
| `map_fit(map)` | shows all of it |
| `map_to_screen(map, x, y)` | where a map pixel is on the screen, as `[x, y]` |
| `map_region_at(map, x, y)` | the id of the region at a screen position, or `nil` |
| `map_border_at(map, x, y [, reach])` | the closest border within `reach` pixels (4), as its two ids, or `nil`. The second id is `nil` at an edge with no region |
| `map_regions(map)` | every id |
| `map_region(map, id)` | `{id, x, y, size, color, neighbours}`; `x`, `y` is a map pixel near its middle, for a label |
| `map_color(map, id, color)` | recolours a region. `nil` brings back the picture's colour |
| `map_borders(map, color [, width])` | every border without a colour of its own. Width 0 hides them |
| `map_border(map, id, id, color)` | the border between two regions. A `nil` id is the edge with no region, a `nil` color resets it |
| `map_outline(map, id, color)` | the whole edge of one region, over its borders. `nil` removes it |

## Engine hooks

The engine calls these global functions if they exist:

- `init()`: once, after `main.va` loads
- `update(dt)`: 60 times a second, `dt = 1/60`
- `draw()`: once per rendered frame
- `intro_sound()`: when the CatEngine logo appears at start-up
- `leave()`: on Android, when the player leaves the app, which may then be closed. Save here

A runtime error stops the game and shows the message and file:line on screen.
The same message is printed to stderr.
