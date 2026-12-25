#include "script/Host.h"

#include "core/Settings.h"
#include "render/Art.h"
#include "render/Png.h"
#include "audio/Audio.h"
#include "net/Web.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <sstream>
#include <stdexcept>

namespace pv {

namespace {

using Args = std::vector<va::Value>;

int toInt(const va::Value& v) {
    return static_cast<int>(std::floor(v.asNum()));
}

Color toColor(const va::Value& v) {
    return static_cast<Color>(static_cast<uint32_t>(static_cast<int64_t>(v.asNum())));
}

// Key tokens in hint text. A script writes "{E}" or "{UP/DOWN}" with an optional label after a bar,
// as in "{DPAD_V|ВВЕРХ/ВНИЗ}". With the keyboard the token shows its key name (or the label), and
// with a gamepad it shows that button's glyph.
struct HintKey {
    const char* name;     // the token name in scripts
    const char* label;    // what the keyboard shows, unless the token gives its own
    const char* glyph;    // the glyph for the button that does this action
};

// The glyph name is the action name the scripts use, so it finds the key or button the player bound.
const HintKey kHintKeys[] = {
    {"E", "E", "e"},
    {"ESC", "ESC", "esc"},
    {"F5", "F5", "f5"},
    {"Q", "Q", "q"},
    {"R", "R", "r"},
    {"L", "L", "l"},
    {"DPAD", "ARROWS", "dpad"},
    {"DPAD_V", "UP/DOWN", "dpad"},
    {"DPAD_H", "LEFT/RIGHT", "dpad"},
};

// The actions a key token stands for. The arrows make a whole group.
std::vector<std::string> actionsOf(const std::string& token) {
    if (token == "DPAD") return {"up", "down", "left", "right"};
    if (token == "DPAD_V") return {"up", "down"};
    if (token == "DPAD_H") return {"left", "right"};
    for (const HintKey& k : kHintKeys) {
        if (token == k.name) return {k.glyph};
    }
    return {};
}

// The key the player bound to an action, in capitals.
std::string boundName(const Input* input, const std::string& action) {
    std::string key = action;
    if (input != nullptr && input->binds.count(action)) key = input->binds.at(action);
    for (char& c : key) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return key;
}

// True when one of the actions is bound to a key other than its default.
bool anyRebound(const Input* input, const std::vector<std::string>& actions) {
    if (input == nullptr) return false;
    for (const std::string& action : actions) {
        auto it = input->binds.find(action);
        if (it != input->binds.end() && it->second != action) return true;
    }
    return false;
}

// A run of hint text: either plain text, or one key token.
struct HintPiece {
    bool isKey = false;
    std::string text;   // the text to draw, or the keyboard label of a key token
    std::string glyph;  // for a key token: the glyph name, such as "e" or "dpad"
};

// Splits hint text into plain text and key tokens. Once the player moves a key, the keyboard label
// names the bound keys instead of the text's own label.
std::vector<HintPiece> splitHint(const std::string& s, const Input* input) {
    std::vector<HintPiece> out;
    std::string plain;
    size_t i = 0;
    while (i < s.size()) {
        const size_t open = s.find('{', i);
        const size_t close = open == std::string::npos ? std::string::npos : s.find('}', open);
        if (close == std::string::npos) break;
        std::string body = s.substr(open + 1, close - open - 1);
        std::string label;
        const size_t bar = body.find('|');
        if (bar != std::string::npos) {
            label = body.substr(bar + 1);
            body = body.substr(0, bar);
        }
        const HintKey* key = nullptr;
        for (const HintKey& k : kHintKeys) {
            if (body == k.name) key = &k;
        }
        if (key == nullptr) {
            // Not a key token, so the braces are ordinary text.
            plain += s.substr(i, close + 1 - i);
            i = close + 1;
            continue;
        }
        plain += s.substr(i, open - i);
        if (!plain.empty()) out.push_back({false, plain, ""});
        plain.clear();
        const std::vector<std::string> actions = actionsOf(key->name);
        std::string text = label.empty() ? key->label : label;
        if (anyRebound(input, actions)) {
            text.clear();
            for (size_t n = 0; n < actions.size(); ++n) {
                if (n > 0) text += "/";
                text += boundName(input, actions[n]);
            }
        }
        out.push_back({true, text, key->glyph});
        i = close + 1;
    }
    plain += s.substr(i);
    if (!plain.empty()) out.push_back({false, plain, ""});
    return out;
}

// The glyph to draw for a key token: the button bound to its action. nullptr when the keyboard labels should be used,
// or when no button does that action.
const Sprite* gamepadGlyph(const HintPiece& piece, const Input* input, const Art* art) {
    if (input == nullptr || art == nullptr || !input->lastPad) return nullptr;
    const std::string style = input->padStyle == "playstation" ? "ps" : "xbox";
    std::string button = piece.glyph;
    if (button != "dpad") {
        auto it = input->padBinds.find(piece.glyph);
        if (it == input->padBinds.end() || it->second.empty()) return nullptr;
        button = it->second;
    }
    return art->find("glyph_" + style + "_" + button);
}

// Width of a glyph, in pixels at the given scale: the 9-pixel button plus one pixel of space.
constexpr int kGlyphWidth = 10;

// Draws hint text and returns its width. Key tokens become glyphs when a gamepad is in use.
int drawHint(Canvas& canvas, const Input* input, const Art* art, const std::string& text, int x, int y, Color c,
             int scale) {
    int cursor = x;
    for (const HintPiece& piece : splitHint(text, input)) {
        if (!piece.isKey) {
            cursor += canvas.drawText(piece.text, cursor, y, c, scale);
        } else if (const Sprite* glyph = gamepadGlyph(piece, input, art)) {
            canvas.blit(*glyph, cursor, y - scale, false, scale);
            cursor += kGlyphWidth * scale;
        } else {
            cursor += canvas.drawText(piece.text, cursor, y, c, scale);
        }
    }
    return cursor - x;
}

// Width of hint text as drawHint would draw it.
int hintWidth(const Input* input, const Art* art, const std::string& text, int scale) {
    int width = 0;
    for (const HintPiece& piece : splitHint(text, input)) {
        if (piece.isKey && gamepadGlyph(piece, input, art) != nullptr) {
            width += kGlyphWidth * scale;
        } else {
            width += Canvas::textWidth(piece.text, scale);
        }
    }
    return width;
}

// Rejects absolute paths and "..", so scripts can only touch files under dataDir.
std::string safePath(const HostState& st, const std::string& name) {
    if (name.empty() || name[0] == '/' || name.find("..") != std::string::npos) {
        throw std::runtime_error("file path must be relative and must not contain '..': " + name);
    }
    return st.dataDir + "/" + name;
}

// A mouse button name, checked so that a typing mistake isn't just a button that never works.
const std::string& mouseButton(const va::Value& v) {
    const std::string& name = v.asStr();
    if (name != "left" && name != "middle" && name != "right") {
        throw std::runtime_error("unknown mouse button '" + name + "': use \"left\", \"middle\" or \"right\"");
    }
    return name;
}

// The generator that asks the operating system for every number.
std::random_device& systemRandom() {
    static std::random_device device;
    return device;
}

int randomBetween(const Args& a, const char* name, const std::function<int(int, int)>& pick) {
    const int lo = toInt(a[0]);
    const int hi = toInt(a[1]);
    if (hi < lo) throw std::runtime_error(std::string(name) + " needs lo <= hi");
    return pick(lo, hi);
}

RegionMap& mapNamed(HostState& st, const va::Value& name) {
    auto it = st.maps.find(name.asStr());
    if (it == st.maps.end()) throw std::runtime_error("no map named '" + name.asStr() + "': call map_load first");
    return it->second;
}

// The region with this id. nil is "no region", which only borders accept.
int mapRegion(const RegionMap& map, const va::Value& id, bool allowNil = false) {
    if (allowNil && id.isNil()) return 0;
    const int index = map.find(id.asStr());
    if (index == 0) throw std::runtime_error("the map has no region '" + id.asStr() + "'");
    return index;
}

va::Value regionId(const RegionMap& map, int index) {
    if (index == 0) return va::Value();
    return map.region(index).id;
}

va::Value pairOf(va::Value a, va::Value b) {
    auto out = std::make_shared<va::Array>();
    out->push_back(std::move(a));
    out->push_back(std::move(b));
    return out;
}

void need(const Args& a, size_t lo, size_t hi, const char* name) {
    if (a.size() < lo || a.size() > hi) {
        throw std::runtime_error(std::string(name) + " got " + std::to_string(a.size()) + " arguments");
    }
}

}  // namespace

namespace {

// One download for web_get. The thread that runs it holds its own reference, so it can finish after the game moves on.
struct WebJob {
    std::mutex lock;
    bool done = false, ok = false;
    std::string body, error;
};

std::shared_ptr<WebJob> webJob(const std::string& url) {
    static std::mutex lock;
    static std::map<std::string, std::shared_ptr<WebJob>> jobs;
    std::lock_guard<std::mutex> hold(lock);
    auto& job = jobs[url];
    if (job) return job;
    job = std::make_shared<WebJob>();
    if (!webSupported()) {
        job->done = true;
        job->error = "downloading isn't supported on this system";
        return job;
    }
    std::thread([job, url] {
        std::string body, error;
        const bool ok = webGet(url, body, error);
        std::lock_guard<std::mutex> hold(job->lock);
        job->ok = ok;
        job->body = std::move(body);
        job->error = std::move(error);
        job->done = true;
    }).detach();
    return job;
}

}  // namespace

void registerHost(va::Interp& interp, HostState& st) {
    HostState* s = &st;


    // ---- drawing
    interp.defineNative("rgb", [](Args& a) -> va::Value {
        need(a, 3, 3, "rgb");
        return static_cast<double>(rgba(static_cast<uint8_t>(toInt(a[0])), static_cast<uint8_t>(toInt(a[1])),
                                        static_cast<uint8_t>(toInt(a[2]))));
    });
    interp.defineNative("rgba", [](Args& a) -> va::Value {
        need(a, 4, 4, "rgba");
        return static_cast<double>(rgba(static_cast<uint8_t>(toInt(a[0])), static_cast<uint8_t>(toInt(a[1])),
                                        static_cast<uint8_t>(toInt(a[2])), static_cast<uint8_t>(toInt(a[3]))));
    });
    interp.defineNative("clear", [s](Args& a) -> va::Value {
        need(a, 1, 1, "clear");
        s->canvas->clear(toColor(a[0]));
        return va::Value();
    });
    interp.defineNative("fill_rect", [s](Args& a) -> va::Value {
        need(a, 5, 5, "fill_rect");
        s->canvas->fillRect(toInt(a[0]), toInt(a[1]), toInt(a[2]), toInt(a[3]), toColor(a[4]));
        return va::Value();
    });
    interp.defineNative("stroke_rect", [s](Args& a) -> va::Value {
        need(a, 5, 5, "stroke_rect");
        s->canvas->strokeRect(toInt(a[0]), toInt(a[1]), toInt(a[2]), toInt(a[3]), toColor(a[4]));
        return va::Value();
    });
    // draw_sprite(name, x, y [, flipX [, scale [, turns]]]). turns: quarter turns clockwise, 0 to 3.
    interp.defineNative("draw_sprite", [s](Args& a) -> va::Value {
        need(a, 3, 6, "draw_sprite");
        const Sprite* sprite = s->art->find(a[0].asStr());
        if (!sprite) throw std::runtime_error("unknown sprite '" + a[0].asStr() + "'");
        bool flip = a.size() >= 4 && a[3].truthy();
        int scale = a.size() >= 5 ? toInt(a[4]) : 1;
        int turns = a.size() == 6 ? toInt(a[5]) : 0;
        if (turns != 0) {
            s->canvas->blitTurned(*sprite, toInt(a[1]), toInt(a[2]), turns, scale);
        } else {
            s->canvas->blit(*sprite, toInt(a[1]), toInt(a[2]), flip, scale);
        }
        return va::Value();
    });
    interp.defineNative("sprite_size", [s](Args& a) -> va::Value {
        need(a, 1, 1, "sprite_size");
        const Sprite* sprite = s->art->find(a[0].asStr());
        if (!sprite) return va::Value();
        auto out = std::make_shared<va::Array>();
        out->push_back(static_cast<double>(sprite->w));
        out->push_back(static_cast<double>(sprite->h));
        return out;
    });
    interp.defineNative("draw_text", [s](Args& a) -> va::Value {
        need(a, 4, 5, "draw_text");
        int scale = a.size() == 5 ? toInt(a[4]) : 1;
        int w = drawHint(*s->canvas, s->input, s->art, a[0].toString(), toInt(a[1]), toInt(a[2]), toColor(a[3]),
                         scale);
        return static_cast<double>(w);
    });
    interp.defineNative("text_width", [s](Args& a) -> va::Value {
        need(a, 1, 2, "text_width");
        int scale = a.size() == 2 ? toInt(a[1]) : 1;
        return static_cast<double>(hintWidth(s->input, s->art, a[0].toString(), scale));
    });

    // "windows", "macos", "ps4", "android" or "linux": the game's own menus can hide options that only one platform has.
    interp.defineNative("platform_name", [](Args& a) -> va::Value {
        need(a, 0, 0, "platform_name");
#if defined(_WIN32)
        return std::string("windows");
#elif defined(__APPLE__)
        return std::string("macos");
#elif defined(PV_PS4)
        return std::string("ps4");
#elif defined(__ANDROID__)
        return std::string("android");
#else
        return std::string("linux");
#endif
    });

    // ---- sound
    // sfx_define(name, tones): tones is a list of [wave, f0, f1, duration, volume] or
    // [wave, f0, f1, duration, volume, delay]. wave is 0 square, 1 triangle, 2 noise.
    interp.defineNative("sfx_define", [s](Args& a) -> va::Value {
        need(a, 2, 2, "sfx_define");
        std::vector<Tone> tones;
        for (const va::Value& row : *a[1].asArr()) {
            auto r = *row.asArr();
            if (r.size() < 5) throw std::runtime_error("sfx_define: a tone needs at least 5 numbers");
            // The tone's fields: wave, f0, f1, duration, volume, delay, vibrato speed, vibrato depth,
            // breath, formant.
            Tone t{};
            t.wave = static_cast<Wave>(static_cast<int>(r[0].asNum()));
            t.f0 = r[1].asNum();
            t.f1 = r[2].asNum();
            t.dur = r[3].asNum();
            t.vol = r[4].asNum();
            t.delay = r.size() > 5 ? r[5].asNum() : 0.0;
            // Optional voice details: vibrato speed and depth, breath, and a formant (vowel) centre.
            t.vibRate = r.size() > 6 ? r[6].asNum() : 0.0;
            t.vibDepth = r.size() > 7 ? r[7].asNum() : 0.0;
            t.breath = r.size() > 8 ? r[8].asNum() : 0.0;
            t.formant = r.size() > 9 ? r[9].asNum() : 0.0;
            tones.push_back(t);
        }
        if (s->audio) s->audio->defineSound(a[0].asStr(), tones);
        return va::Value();
    });
    interp.defineNative("sfx_play", [s](Args& a) -> va::Value {
        need(a, 1, 1, "sfx_play");
        if (s->audio) s->audio->playSound(a[0].asStr());
        return va::Value();
    });
    // music_define(name, bpm, voices [, once]): each voice is [wave, volume, steps], where steps is a list
    // of note names such as "C4", "-" for a rest, or "~" to hold the note before it. A track defined with `once` true plays one pass, and a track
    // asked for meanwhile starts when it ends.
    interp.defineNative("music_define", [s](Args& a) -> va::Value {
        need(a, 3, 4, "music_define");
        Track track{};
        track.bpm = a[1].asNum();
        track.once = a.size() > 3 && a[3].truthy();
        for (const va::Value& row : *a[2].asArr()) {
            auto r = *row.asArr();
            if (r.size() != 3) throw std::runtime_error("music_define: a voice needs wave, volume and steps");
            Voice v{};
            v.wave = static_cast<Wave>(static_cast<int>(r[0].asNum()));
            v.vol = r[1].asNum();
            for (const va::Value& step : *r[2].asArr()) v.steps.push_back(step.asStr());
            track.voices.push_back(v);
        }
        if (s->audio) s->audio->defineTrack(a[0].asStr(), track);
        return va::Value();
    });
    interp.defineNative("music_play", [s](Args& a) -> va::Value {
        need(a, 1, 1, "music_play");
        if (s->audio) s->audio->playTrack(a[0].asStr());
        return va::Value();
    });
    // audio_set(music, sound): turns the music and the sound effects on or off.
    interp.defineNative("audio_set", [s](Args& a) -> va::Value {
        need(a, 2, 2, "audio_set");
        if (s->audio) {
            s->audio->setMusicOn(a[0].truthy());
            s->audio->setSoundOn(a[1].truthy());
        }
        return va::Value();
    });
    interp.defineNative("audio_active", [s](Args& a) -> va::Value {
        need(a, 0, 0, "audio_active");
        return s->audio != nullptr && s->audio->active();
    });

    // font_large(): true while the large font is in use.
    interp.defineNative("font_large", [](Args& a) -> va::Value {
        need(a, 0, 0, "font_large");
        return Canvas::largeFont();
    });

    // font_set("classic" or "large"): the font used for all text from now on.
    interp.defineNative("font_set", [](Args& a) -> va::Value {
        need(a, 1, 1, "font_set");
        Canvas::setLargeFont(a[0].asStr() == "large");
        return va::Value();
    });

    // ---- input
    interp.defineNative("key_down", [s](Args& a) -> va::Value {
        need(a, 1, 1, "key_down");
        return s->input->down.count(a[0].asStr()) > 0;
    });
    // key_bind("e", "k"): the physical key "k" now does what "e" does. The engine maps keys
    // from this table, so every key_pressed check follows the new key.
    interp.defineNative("key_bind", [s](Args& a) -> va::Value {
        need(a, 2, 2, "key_bind");
        const std::string action = a[0].asStr();
        if (s->input->binds.count(action) == 0) {
            throw std::runtime_error("key_bind: unknown action " + action);
        }
        s->input->binds[action] = a[1].asStr();
        return va::Value();
    });
    // The physical key bound to an action, such as "k".
    interp.defineNative("key_binding", [s](Args& a) -> va::Value {
        need(a, 1, 1, "key_binding");
        auto it = s->input->binds.find(a[0].asStr());
        if (it == s->input->binds.end()) throw std::runtime_error("key_binding: unknown action " + a[0].asStr());
        return it->second;
    });
    // The next key pressed, as a physical name, or nil. Used to choose a new key.
    interp.defineNative("key_capture", [s](Args& a) -> va::Value {
        need(a, 0, 0, "key_capture");
        for (const std::string& name : s->rawInput->pressed) {
            if (name.rfind("pad:", 0) != 0) return name;
        }
        return va::Value();
    });
    // Gamepad buttons, by their place on the pad: "a", "b", "x", "y", "lb", "rb", "start", "select". An action can
    // have one button, or "" for none.
    interp.defineNative("pad_bind", [s](Args& a) -> va::Value {
        need(a, 2, 2, "pad_bind");
        if (s->input->binds.count(a[0].asStr()) == 0) throw std::runtime_error("pad_bind: unknown action " + a[0].asStr());
        s->input->padBinds[a[0].asStr()] = a[1].asStr();
        return va::Value();
    });
    // The button bound to an action, or "" for none.
    interp.defineNative("pad_binding", [s](Args& a) -> va::Value {
        need(a, 1, 1, "pad_binding");
        auto it = s->input->padBinds.find(a[0].asStr());
        return it == s->input->padBinds.end() ? std::string() : it->second;
    });
    // The next gamepad button pressed, or nil. Directions don't count. Used to choose a new button.
    interp.defineNative("pad_capture", [s](Args& a) -> va::Value {
        need(a, 0, 0, "pad_capture");
        for (const std::string& name : s->rawInput->pressed) {
            if (name.rfind("pad:", 0) != 0) continue;
            const std::string button = name.substr(4);
            if (button != "up" && button != "down" && button != "left" && button != "right") return button;
        }
        return va::Value();
    });
    // How a held gamepad direction repeats: first after `delay` updates (60 a second), then every `every` updates.
    // pad_repeat(0, 1) turns repeating off.
    interp.defineNative("pad_repeat", [s](Args& a) -> va::Value {
        need(a, 2, 2, "pad_repeat");
        const double delay = a[0].asNum(), every = a[1].asNum();
        if (delay < 0 || every < 1) throw std::runtime_error("pad_repeat: delay must be 0 or more, and every 1 or more");
        s->input->repeatDelay = static_cast<int>(delay);
        s->input->repeatEvery = static_cast<int>(every);
        return va::Value();
    });
    // The glyph sprite of a button for the connected pad, such as "glyph_ps_a".
    interp.defineNative("pad_glyph", [s](Args& a) -> va::Value {
        need(a, 1, 1, "pad_glyph");
        const std::string style = s->input->padStyle == "playstation" ? "ps" : "xbox";
        return "glyph_" + style + "_" + a[0].asStr();
    });
    interp.defineNative("key_pressed", [s](Args& a) -> va::Value {
        need(a, 1, 1, "key_pressed");
        return s->input->pressed.count(a[0].asStr()) > 0;
    });

    // ---- mouse. Positions are in screen pixels, like SCREEN_W and SCREEN_H.
    interp.defineNative("mouse_x", [s](Args& a) -> va::Value {
        need(a, 0, 0, "mouse_x");
        s->input->mouse.wanted = true;
        return s->input->mouse.x;
    });
    interp.defineNative("mouse_y", [s](Args& a) -> va::Value {
        need(a, 0, 0, "mouse_y");
        s->input->mouse.wanted = true;
        return s->input->mouse.y;
    });
    // True while the pointer is over the window.
    interp.defineNative("mouse_inside", [s](Args& a) -> va::Value {
        need(a, 0, 0, "mouse_inside");
        s->input->mouse.wanted = true;
        return s->input->mouse.inside;
    });
    interp.defineNative("mouse_down", [s](Args& a) -> va::Value {
        need(a, 1, 1, "mouse_down");
        s->input->mouse.wanted = true;
        return s->input->mouse.down.count(mouseButton(a[0])) > 0;
    });
    interp.defineNative("mouse_pressed", [s](Args& a) -> va::Value {
        need(a, 1, 1, "mouse_pressed");
        s->input->mouse.wanted = true;
        return s->input->mouse.pressed.count(mouseButton(a[0])) > 0;
    });
    interp.defineNative("mouse_released", [s](Args& a) -> va::Value {
        need(a, 1, 1, "mouse_released");
        s->input->mouse.wanted = true;
        return s->input->mouse.released.count(mouseButton(a[0])) > 0;
    });
    // Notches the wheel turned since the last update. Up is positive. A touchpad gives fractions.
    interp.defineNative("mouse_wheel", [s](Args& a) -> va::Value {
        need(a, 0, 0, "mouse_wheel");
        s->input->mouse.wanted = true;
        return s->input->mouse.wheel;
    });

    // ---- touchscreen. A finger is the mouse's left button, except one that steers the joystick.
    // True while the player's last input was a finger.
    interp.defineNative("touch_active", [s](Args& a) -> va::Value {
        need(a, 0, 0, "touch_active");
        return s->input->touch.active;
    });
    // touch_screen(true): fingers touch the game itself, and there is no on-screen gamepad.
    interp.defineNative("touch_screen", [s](Args& a) -> va::Value {
        need(a, 1, 1, "touch_screen");
        s->input->touch.screen = a[0].truthy();
        return va::Value();
    });
    // touch_stick(true): there is a joystick in the bottom left corner, and a finger that lands on it steers. Needs
    // touch_screen.
    interp.defineNative("touch_stick", [s](Args& a) -> va::Value {
        need(a, 1, 1, "touch_stick");
        s->input->touch.stick = a[0].truthy();
        return va::Value();
    });
    interp.defineNative("stick_x", [s](Args& a) -> va::Value {
        need(a, 0, 0, "stick_x");
        return s->input->touch.stickX;
    });
    interp.defineNative("stick_y", [s](Args& a) -> va::Value {
        need(a, 0, 0, "stick_y");
        return s->input->touch.stickY;
    });
    // Pixels at the left and right edge that a camera may cover.
    interp.defineNative("safe_left", [s](Args& a) -> va::Value {
        need(a, 0, 0, "safe_left");
        return s->input->touch.safe.left;
    });
    interp.defineNative("safe_right", [s](Args& a) -> va::Value {
        need(a, 0, 0, "safe_right");
        return s->input->touch.safe.right;
    });
    // key_press("e"): for the rest of this update, key_pressed("e") is true, as if the player had pressed it. For
    // buttons that a finger or the mouse clicks.
    interp.defineNative("key_press", [s](Args& a) -> va::Value {
        need(a, 1, 1, "key_press");
        s->input->pressed.insert(a[0].asStr());
        return va::Value();
    });

    // ---- region maps (render/RegionMap.h). A region's id is its colour in the PNG, such as "c81e1e".
    // map_load("europe") reads assets/maps/europe.png. Returns how many regions it has.
    interp.defineNative("map_load", [s](Args& a) -> va::Value {
        need(a, 1, 1, "map_load");
        const std::string& name = a[0].asStr();
        if (name.empty() || name.find_first_of("/\\:") != std::string::npos || name.find("..") != std::string::npos) {
            throw std::runtime_error("map_load needs the name of a file in assets/maps, without .png: " + name);
        }
        const std::string path = s->gameDir + "/assets/maps/" + name + ".png";
        Sprite picture;
        if (!readPng(path, picture)) throw std::runtime_error("could not read the map " + path);
        RegionMap map(picture);
        map.setView(0, 0, s->canvas->width(), s->canvas->height());
        return s->maps.insert_or_assign(name, std::move(map)).first->second.count();
    });
    // map_view(map, x, y, w, h): the part of the screen the map is drawn in.
    interp.defineNative("map_view", [s](Args& a) -> va::Value {
        need(a, 5, 5, "map_view");
        mapNamed(*s, a[0]).setView(toInt(a[1]), toInt(a[2]), toInt(a[3]), toInt(a[4]));
        return va::Value();
    });
    interp.defineNative("map_draw", [s](Args& a) -> va::Value {
        need(a, 1, 1, "map_draw");
        mapNamed(*s, a[0]).draw(*s->canvas);
        return va::Value();
    });
    // map_zoom(map [, factor [, x, y]]): zooms around a screen point, or the middle of the view. Returns the zoom.
    interp.defineNative("map_zoom", [s](Args& a) -> va::Value {
        need(a, 1, 4, "map_zoom");
        if (a.size() == 3) throw std::runtime_error("map_zoom needs both x and y");
        RegionMap& map = mapNamed(*s, a[0]);
        if (a.size() == 2) map.zoomBy(a[1].asNum(), map.viewMiddleX(), map.viewMiddleY());
        if (a.size() == 4) map.zoomBy(a[1].asNum(), a[2].asNum(), a[3].asNum());
        return map.zoom();
    });
    // map_pan(map, dx, dy): moves the map by screen pixels.
    interp.defineNative("map_pan", [s](Args& a) -> va::Value {
        need(a, 3, 3, "map_pan");
        mapNamed(*s, a[0]).pan(a[1].asNum(), a[2].asNum());
        return va::Value();
    });
    // map_center(map, x, y [, zoom]): looks at a map pixel.
    interp.defineNative("map_center", [s](Args& a) -> va::Value {
        need(a, 3, 4, "map_center");
        RegionMap& map = mapNamed(*s, a[0]);
        if (a.size() == 4) map.setZoom(a[3].asNum());
        map.center(a[1].asNum(), a[2].asNum());
        return va::Value();
    });
    interp.defineNative("map_fit", [s](Args& a) -> va::Value {
        need(a, 1, 1, "map_fit");
        mapNamed(*s, a[0]).fit();
        return va::Value();
    });
    // map_to_screen(map, x, y): where a map pixel is on the screen, as [x, y].
    interp.defineNative("map_to_screen", [s](Args& a) -> va::Value {
        need(a, 3, 3, "map_to_screen");
        double x = 0, y = 0;
        mapNamed(*s, a[0]).toScreen(a[1].asNum(), a[2].asNum(), x, y);
        return pairOf(x, y);
    });
    // map_region_at(map, x, y): the id of the region at a screen point, or nil.
    interp.defineNative("map_region_at", [s](Args& a) -> va::Value {
        need(a, 3, 3, "map_region_at");
        const RegionMap& map = mapNamed(*s, a[0]);
        return regionId(map, map.regionAt(toInt(a[1]), toInt(a[2])));
    });
    // map_border_at(map, x, y [, reach]): the closest border within `reach` screen pixels (4 if left out), as the two
    // ids it separates, or nil. The second id is nil where the region meets no other region.
    interp.defineNative("map_border_at", [s](Args& a) -> va::Value {
        need(a, 3, 4, "map_border_at");
        const RegionMap& map = mapNamed(*s, a[0]);
        const int reach = a.size() == 4 ? std::clamp(toInt(a[3]), 1, 64) : 4;
        int first = 0, second = 0;
        if (!map.borderAt(toInt(a[1]), toInt(a[2]), reach, first, second)) return va::Value();
        return pairOf(regionId(map, first), regionId(map, second));
    });
    // map_regions(map): every region's id, in the order they appear in the picture.
    interp.defineNative("map_regions", [s](Args& a) -> va::Value {
        need(a, 1, 1, "map_regions");
        const RegionMap& map = mapNamed(*s, a[0]);
        auto out = std::make_shared<va::Array>();
        for (int i = 1; i <= map.count(); ++i) out->push_back(map.region(i).id);
        return out;
    });
    // map_region(map, id): {id, x, y, size, color, neighbours}. x and y are a map pixel near its middle.
    interp.defineNative("map_region", [s](Args& a) -> va::Value {
        need(a, 2, 2, "map_region");
        const RegionMap& map = mapNamed(*s, a[0]);
        const RegionMap::Region& r = map.region(mapRegion(map, a[1]));
        auto neighbours = std::make_shared<va::Array>();
        for (int n : r.neighbours) neighbours->push_back(map.region(n).id);
        auto out = std::make_shared<std::unordered_map<std::string, va::Value>>();
        (*out)["id"] = r.id;
        (*out)["x"] = r.x;
        (*out)["y"] = r.y;
        (*out)["size"] = r.size;
        (*out)["color"] = static_cast<double>(r.color);
        (*out)["neighbours"] = neighbours;
        return out;
    });
    // map_color(map, id, color): nil brings back the colour from the picture.
    interp.defineNative("map_color", [s](Args& a) -> va::Value {
        need(a, 3, 3, "map_color");
        RegionMap& map = mapNamed(*s, a[0]);
        const int index = mapRegion(map, a[1]);
        if (a[2].isNil()) {
            map.resetColor(index);
        } else {
            map.setColor(index, toColor(a[2]));
        }
        return va::Value();
    });
    // map_borders(map, color [, width]): every border without a colour of its own. Width is in screen pixels.
    interp.defineNative("map_borders", [s](Args& a) -> va::Value {
        need(a, 2, 3, "map_borders");
        mapNamed(*s, a[0]).setBorders(toColor(a[1]), a.size() == 3 ? toInt(a[2]) : 1);
        return va::Value();
    });
    // map_border(map, id, id, color): one border. A nil id is the edge with no region, a nil color resets it.
    interp.defineNative("map_border", [s](Args& a) -> va::Value {
        need(a, 4, 4, "map_border");
        RegionMap& map = mapNamed(*s, a[0]);
        const int first = mapRegion(map, a[1], true);
        const int second = mapRegion(map, a[2], true);
        if (first == second) throw std::runtime_error("map_border needs two different regions");
        if (a[3].isNil()) {
            map.resetBorder(first, second);
        } else {
            map.setBorder(first, second, toColor(a[3]));
        }
        return va::Value();
    });
    // map_outline(map, id, color): the whole edge of a region, over its borders. nil removes it.
    interp.defineNative("map_outline", [s](Args& a) -> va::Value {
        need(a, 3, 3, "map_outline");
        RegionMap& map = mapNamed(*s, a[0]);
        const int index = mapRegion(map, a[1]);
        if (a[2].isNil()) {
            map.resetOutline(index);
        } else {
            map.setOutline(index, toColor(a[2]));
        }
        return va::Value();
    });

    // ---- randomness and time
    // random() and random_int() give the same numbers every run, which keeps tests repeatable. random_seed() makes
    // them different every run. random_seed(n) picks one repeatable run.
    interp.defineNative("random_seed", [s](Args& a) -> va::Value {
        need(a, 0, 1, "random_seed");
        if (a.size() == 1) {
            s->rng.seed(static_cast<uint32_t>(static_cast<int64_t>(a[0].asNum())));
        } else {
            std::random_device& device = systemRandom();
            std::seed_seq seed{device(), device(), device(), device(), device(), device(), device(), device()};
            s->rng.seed(seed);
        }
        return va::Value();
    });
    // The same as random() and random_int(), but every number comes from the operating system. No seed affects them.
    interp.defineNative("true_random", [](Args& a) -> va::Value {
        need(a, 0, 0, "true_random");
        return std::uniform_real_distribution<double>(0.0, 1.0)(systemRandom());
    });
    interp.defineNative("true_random_int", [](Args& a) -> va::Value {
        need(a, 2, 2, "true_random_int");
        return randomBetween(a, "true_random_int", [](int lo, int hi) {
            return std::uniform_int_distribution<int>(lo, hi)(systemRandom());
        });
    });
    interp.defineNative("random_int", [s](Args& a) -> va::Value {
        need(a, 2, 2, "random_int");
        return randomBetween(a, "random_int", [s](int lo, int hi) {
            return std::uniform_int_distribution<int>(lo, hi)(s->rng);
        });
    });
    interp.defineNative("random", [s](Args& a) -> va::Value {
        need(a, 0, 0, "random");
        std::uniform_real_distribution<double> dist(0.0, 1.0);
        return dist(s->rng);
    });
    interp.defineNative("time_now", [s](Args& a) -> va::Value {
        need(a, 0, 0, "time_now");
        return s->elapsed;
    });
    // local_date(): today's date on this device, as [year, month, day], with month and day counted from 1.
    // For seasonal things such as Christmas. --date YYYY-MM-DD pretends it's another day.
    interp.defineNative("local_date", [s](Args& a) -> va::Value {
        need(a, 0, 0, "local_date");
        int y = 1970, m = 1, d = 1;
        if (s->date.empty() || std::sscanf(s->date.c_str(), "%d-%d-%d", &y, &m, &d) != 3) {
            std::time_t now = std::time(nullptr);
            std::tm local{};
#if defined(_WIN32)
            localtime_s(&local, &now);
#else
            localtime_r(&now, &local);
#endif
            y = local.tm_year + 1900;
            m = local.tm_mon + 1;
            d = local.tm_mday;
        }
        auto out = std::make_shared<va::Array>();
        out->push_back(static_cast<double>(y));
        out->push_back(static_cast<double>(m));
        out->push_back(static_cast<double>(d));
        return out;
    });
    interp.defineNative("quit", [s](Args& a) -> va::Value {
        need(a, 0, 0, "quit");
        s->quit = true;
        return va::Value();
    });

    // ---- files (only inside the data directory)
    interp.defineNative("read_file", [s](Args& a) -> va::Value {
        need(a, 1, 1, "read_file");
        std::ifstream in(safePath(*s, a[0].asStr()));
        if (!in) return va::Value();
        std::stringstream ss;
        ss << in.rdbuf();
        return ss.str();
    });
    interp.defineNative("write_file", [s](Args& a) -> va::Value {
        need(a, 2, 2, "write_file");
        std::ofstream out(safePath(*s, a[0].asStr()), std::ios::trunc);
        if (!out) return false;
        out << a[1].asStr();
        return static_cast<bool>(out);
    });
    // ---- achievements (core/Achievements.h). The game defines them and sets the counters; the engine
    // unlocks them and keeps the save text.
    interp.defineNative("ach_define", [s](Args& a) -> va::Value {
        need(a, 3, 3, "ach_define");
        s->achievements.define(a[0].asStr(), a[1].asStr(), a[2].asNum());
        return va::Value();
    });
    interp.defineNative("ach_set", [s](Args& a) -> va::Value {
        need(a, 2, 2, "ach_set");
        s->achievements.set(a[0].asStr(), a[1].asNum());
        return va::Value();
    });
    interp.defineNative("ach_add", [s](Args& a) -> va::Value {
        need(a, 2, 2, "ach_add");
        s->achievements.add(a[0].asStr(), a[1].asNum());
        return va::Value();
    });
    interp.defineNative("ach_get", [s](Args& a) -> va::Value {
        need(a, 1, 1, "ach_get");
        return s->achievements.get(a[0].asStr());
    });
    interp.defineNative("ach_has", [s](Args& a) -> va::Value {
        need(a, 1, 1, "ach_has");
        return s->achievements.has(a[0].asStr());
    });
    interp.defineNative("ach_count", [s](Args& a) -> va::Value {
        need(a, 0, 0, "ach_count");
        return static_cast<double>(s->achievements.unlockedCount());
    });
    // Unlocks what has reached its number. Returns the ids unlocked by this call, as an array.
    interp.defineNative("ach_check", [s](Args& a) -> va::Value {
        need(a, 0, 0, "ach_check");
        auto out = std::make_shared<va::Array>();
        for (const std::string& id : s->achievements.check()) out->push_back(id);
        return out;
    });
    interp.defineNative("ach_reset", [s](Args& a) -> va::Value {
        need(a, 0, 0, "ach_reset");
        s->achievements.reset();
        return va::Value();
    });
    interp.defineNative("ach_unlocked_text", [s](Args& a) -> va::Value {
        need(a, 0, 0, "ach_unlocked_text");
        return s->achievements.unlockedText();
    });
    interp.defineNative("ach_counters_text", [s](Args& a) -> va::Value {
        need(a, 0, 0, "ach_counters_text");
        return s->achievements.countersText();
    });
    interp.defineNative("ach_load_unlocked", [s](Args& a) -> va::Value {
        need(a, 1, 1, "ach_load_unlocked");
        s->achievements.loadUnlocked(a[0].asStr());
        return va::Value();
    });
    interp.defineNative("ach_load_counters", [s](Args& a) -> va::Value {
        need(a, 1, 1, "ach_load_counters");
        s->achievements.loadCounters(a[0].asStr());
        return va::Value();
    });
    // Names of the .txt save files in the save folder, newest first.
    interp.defineNative("list_saves", [s](Args& a) -> va::Value {
        need(a, 0, 0, "list_saves");
        std::vector<std::pair<std::filesystem::file_time_type, std::string>> saves;
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(s->dataDir, ec)) {
            if (entry.is_regular_file() && entry.path().extension() == ".txt") {
                saves.emplace_back(entry.last_write_time(), entry.path().filename().string());
            }
        }
        std::sort(saves.begin(), saves.end(), [](const auto& x, const auto& y) {
            if (x.first != y.first) return x.first > y.first;
            return x.second < y.second;
        });
        auto out = std::make_shared<va::Array>();
        for (const auto& save : saves) out->push_back(save.second);
        return out;
    });
    // Deletes one save file from the save folder. Returns false if it couldn't be removed.
    interp.defineNative("delete_save", [s](Args& a) -> va::Value {
        need(a, 1, 1, "delete_save");
        std::string name = a[0].asStr();
        if (name.empty() || name.find('/') != std::string::npos || name.find("..") != std::string::npos) {
            return false;
        }
        std::error_code ec;
        return std::filesystem::remove(s->dataDir + "/" + name, ec);
    });
    // ---- downloading (the PS4 only for now)
    // web_get(url) starts downloading a small text file the first time, on its own thread, and returns nil while it
    // runs. Later calls return the text when it is done, or false when it failed (web_error(url) says why). Each
    // address is downloaded once per run.
    interp.defineNative("web_supported", [](Args& a) -> va::Value {
        need(a, 0, 0, "web_supported");
        return webSupported();
    });
    interp.defineNative("web_get", [](Args& a) -> va::Value {
        need(a, 1, 1, "web_get");
        auto job = webJob(a[0].asStr());
        std::lock_guard<std::mutex> hold(job->lock);
        if (!job->done) return va::Value();
        if (!job->ok) return false;
        return job->body;
    });
    interp.defineNative("web_error", [](Args& a) -> va::Value {
        need(a, 1, 1, "web_error");
        auto job = webJob(a[0].asStr());
        std::lock_guard<std::mutex> hold(job->lock);
        return job->done && !job->ok ? job->error : std::string();
    });
    // ---- settings (in the config folder, not the save folder)
    interp.defineNative("setting_get", [s](Args& a) -> va::Value {
        need(a, 2, 2, "setting_get");
        return s->settings->get(a[0].asStr(), a[1].asStr());
    });
    interp.defineNative("setting_set", [s](Args& a) -> va::Value {
        need(a, 2, 2, "setting_set");
        s->settings->set(a[0].asStr(), a[1].asStr());
        return va::Value();
    });
    interp.defineNative("settings_save", [s](Args& a) -> va::Value {
        need(a, 0, 0, "settings_save");
        return s->settings->save();
    });
    // True until the player has picked a language on first launch.
    interp.defineNative("first_launch_pending", [s](Args& a) -> va::Value {
        need(a, 0, 0, "first_launch_pending");
        return !std::filesystem::exists(s->configDir + "/firstLaunchDone");
    });
    interp.defineNative("mark_first_launch_done", [s](Args& a) -> va::Value {
        need(a, 0, 0, "mark_first_launch_done");
        std::ofstream marker(s->configDir + "/firstLaunchDone", std::ios::trunc);
        return static_cast<bool>(marker);
    });

    interp.defineNative("file_exists", [s](Args& a) -> va::Value {
        need(a, 1, 1, "file_exists");
        return static_cast<bool>(std::ifstream(safePath(*s, a[0].asStr())));
    });
}

}  // namespace pv
