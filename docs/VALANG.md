# VaLang reference

VaLang is the scripting language PCValley's game logic is written in. It is dynamically
typed, has C-like syntax, and is interpreted by the engine in `engine/src/script/`.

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

Defined in `engine/src/script/Host.cpp`. Colors are packed numbers from `rgb`/`rgba`.

- Drawing: `clear(color)`, `fill_rect(x, y, w, h, color)`, `stroke_rect(x, y, w, h, color)`,
  `draw_sprite(name, x, y [, flipX])`, `sprite_size(name)`,
  `draw_text(text, x, y, color [, scale])`, `text_width(text [, scale])`
- Color: `rgb(r, g, b)`, `rgba(r, g, b, a)`
- Input: `key_down(name)` (held), `key_pressed(name)` (went down since the last update). Names are actions (`"e"`, `"esc"`, `"up"`, ...), not physical keys. `key_binding(action)` gives the physical key an action uses, `key_bind(action, key)` changes it, and `key_capture()` returns the next physical key pressed (or `nil`), for rebinding.
  Names: `a`–`z`, `0`–`9`, `up down left right space tab esc enter f5 f6`.
- Random and time: `random()` in [0, 1), `random_int(lo, hi)` inclusive, `time_now()`
- Files (relative to the `saves/` folder only): `read_file(name)` (string or nil),
  `write_file(name, text)` (bool), `file_exists(name)`
- `quit()` closes the game after the current frame.
- Globals: `SCREEN_W` (480), `SCREEN_H` (270).

## Engine hooks

The engine calls these global functions if they exist:

- `init()`: once, after `main.va` loads
- `update(dt)`: 60 times a second, `dt = 1/60`
- `draw()`: once per rendered frame

A runtime error stops the game and shows the message and file:line on screen.
The same message is printed to stderr.
