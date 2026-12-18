#include <iostream>
#include "render/Art.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

#include "render/Png.h"

namespace pv {

namespace {

// Small deterministic hash so the generated art is the same on every run.
uint32_t hash2(int x, int y, uint32_t seed) {
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

Color shade(Color c, int delta) {
    auto clamp8 = [](int v) { return static_cast<uint8_t>(std::clamp(v, 0, 255)); };
    int r = static_cast<int>((c >> 16) & 0xFF) + delta;
    int g = static_cast<int>((c >> 8) & 0xFF) + delta;
    int b = static_cast<int>(c & 0xFF) + delta;
    return rgba(clamp8(r), clamp8(g), clamp8(b), static_cast<uint8_t>(c >> 24));
}

Sprite makeSprite(int w, int h, const std::function<Color(int, int)>& pixel) {
    Sprite s;
    s.w = w;
    s.h = h;
    s.pixels.resize(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) s.pixels[static_cast<size_t>(y) * w + x] = pixel(x, y);
    }
    return s;
}

// Fills a textured background: base color plus a little per-pixel noise.
// Controller button glyphs are 9x9 pixels: a round button with a letter or symbol on it, or a
// rounded shoulder button with a short label. Letters are 3x5 pixels.
constexpr int kGlyphSize = 9;

// True if pixel (x, y) is part of the 3x5 letter `rows` drawn at (ox, oy).
bool letterAt(int x, int y, const char* const* rows, int ox, int oy) {
    const int lx = x - ox;
    const int ly = y - oy;
    if (lx < 0 || lx >= 3 || ly < 0 || ly >= 5) return false;
    return rows[ly][lx] == '1';
}

const char* const kLetterA[5] = {"010", "101", "111", "101", "101"};
const char* const kLetterB[5] = {"110", "101", "110", "101", "110"};
const char* const kLetterX[5] = {"101", "101", "010", "101", "101"};
const char* const kLetterY[5] = {"101", "101", "010", "010", "010"};
const char* const kLetterL[5] = {"100", "100", "100", "100", "111"};
const char* const kLetter1[5] = {"010", "110", "010", "010", "111"};
const char* const kLetterR[5] = {"110", "101", "110", "101", "101"};
const char* const kLetterO[5] = {"111", "101", "101", "101", "111"};
const char* const kLetterP[5] = {"110", "101", "110", "100", "100"};

// A round button filled with `fill`, with `ink` where `mark` is true.
Sprite roundButton(Color fill, Color ink, const std::function<bool(int, int)>& mark) {
    return makeSprite(kGlyphSize, kGlyphSize, [=](int x, int y) {
        const int dx = x - 4;
        const int dy = y - 4;
        if (dx * dx + dy * dy > 20) return static_cast<Color>(0);
        return mark(x, y) ? ink : fill;
    });
}

// A rounded shoulder button with a two-character label.
Sprite shoulderButton(const char* const* first, const char* const* second) {
    const Color body = rgba(70, 70, 80);
    const Color ink = rgba(235, 235, 240);
    return makeSprite(kGlyphSize, kGlyphSize, [=](int x, int y) {
        if (y < 1 || y > 7) return static_cast<Color>(0);
        if (letterAt(x, y, first, 1, 2) || letterAt(x, y, second, 5, 2)) return ink;
        return body;
    });
}

// A small flat button, as wide as a glyph and five pixels tall, such as Start or Options.
Sprite smallButton(const std::function<bool(int, int)>& mark) {
    const Color body = rgba(70, 70, 80);
    const Color ink = rgba(235, 235, 240);
    return makeSprite(kGlyphSize, kGlyphSize, [=](int x, int y) {
        if (y < 2 || y > 6) return static_cast<Color>(0);
        if ((x == 0 || x == 8) && (y == 2 || y == 6)) return static_cast<Color>(0);  // rounded corners
        return mark(x, y) ? ink : body;
    });
}

// A D-pad: a plus sign.
Sprite dpadGlyph() {
    const Color arm = rgba(225, 225, 230);
    return makeSprite(kGlyphSize, kGlyphSize, [=](int x, int y) {
        const bool vertical = x >= 3 && x <= 5;
        const bool horizontal = y >= 3 && y <= 5;
        return (vertical || horizontal) ? arm : static_cast<Color>(0);
    });
}

// The Union Jack, 24x16. Used on its own and as the left half of the English flag.
Color ukFlagPixel(int x, int y) {
    const Color blue = rgba(1, 33, 105);
    const Color white = rgba(255, 255, 255);
    const Color red = rgba(200, 16, 46);
    double fx = x + 0.5;
    double fy = y + 0.5;
    // Diagonals run corner to corner; their distance is measured along x.
    double d1 = std::fabs(fy * 1.6 - fx);
    double d2 = std::fabs(fy * 1.6 + fx - 24);
    if (std::fabs(fx - 12) < 2.5 || std::fabs(fy - 8) < 2) {
        return (std::fabs(fx - 12) < 1.2 || std::fabs(fy - 8) < 1) ? red : white;
    }
    if (d1 < 2.6 || d2 < 2.6) return (d1 < 1.1 || d2 < 1.1) ? red : white;
    return blue;
}

// The US flag, 24x16: thirteen stripes, and a blue canton with a grid of stars.
// Used on its own and as the right half of the English flag.
Color usFlagPixel(int x, int y) {
    const Color red = rgba(178, 34, 52);
    const Color white = rgba(255, 255, 255);
    const Color blue = rgba(60, 59, 110);
    const bool canton = x < 10 && y < 9;
    if (canton) {
        const bool star = x % 2 == 1 && y % 2 == 1;
        return star ? white : blue;
    }
    const int stripe = y * 13 / 16;
    return stripe % 2 == 0 ? red : white;
}

// The poses Mars is drawn in.
// Round is Mars after too much food: the same cat, with a round body.
enum class MarsPose { Walk1, Walk2, Sleep, Rub, Idle, Round };

// Mars, the cat: a brown tabby with a white muzzle and chest, drawn from the reference photos.
Sprite marsSprite(MarsPose pose) {
    const bool curled = pose == MarsPose::Sleep;
    const bool sitting = pose == MarsPose::Idle;
    const bool round = pose == MarsPose::Round;
    const int w = 16;
    const int h = curled ? 9 : (round ? 16 : 12);
    const Color fur = rgba(176, 128, 78);
    const Color stripe = rgba(88, 58, 34);
    const Color light = rgba(236, 226, 210);
    const Color outline = rgba(40, 30, 25);
    const Color eye = rgba(150, 200, 90);
    const Color nose = rgba(230, 130, 140);
    const int legs = pose == MarsPose::Walk2 ? 1 : 0;
    // The shape is worked out first, then coloured, so the outline is one pixel all round.
    auto inside = [&](int x, int y) -> bool {
        const double px = x + 0.5;
        const double py = y + 0.5;
        if (round) {
            // The body is a circle, sixteen pixels across.
            const double dx = (px - 8.0) / 7.6, dy = (py - 8.0) / 7.6;
            return dx * dx + dy * dy <= 1.0;
        }
        if (curled) {
            const double bx = (px - 7.0) / 6.5, by = (py - 5.5) / 2.8;
            const double hx = (px - 13.2) / 2.4, hy = (py - 4.6) / 2.4;
            const bool tail = py > 6.5 && px < 4.0 && px > 0.5;
            return bx * bx + by * by <= 1.0 || hx * hx + hy * hy <= 1.0 || tail;
        }
        if (sitting) {
            // Sitting upright: a tall body, the head high, both front legs down, the tail curled.
            const double bx = (px - 6.5) / 4.8, by = (py - 7.6) / 3.8;
            const double hx = (px - 11.8) / 3.0, hy = (py - 4.4) / 3.0;
            const bool ear = ((x == 10 || x == 11) || (x == 12 || x == 13)) && y >= 0 && y <= 2;
            const bool front = y >= 10 && y <= 11 && (x == 9 || x == 10);
            const bool tail = (x == 0 && y >= 8 && y <= 10) || (x == 1 && y == 11) || (x == 2 && y == 11);
            return bx * bx + by * by <= 1.0 || hx * hx + hy * hy <= 1.0 || ear || front || tail;
        }
        const double bx = (px - 6.5) / 5.6, by = (py - 7.0) / 3.2;
        // Rubbing against someone lowers his head.
        const double headY = pose == MarsPose::Rub ? 6.5 : 5.0;
        const double hx = (px - 12.0) / 3.1, hy = (py - headY) / 3.1;
        const bool ear = ((x == 10 || x == 11) || (x == 12 || x == 13)) && y >= 1 && y <= 3;
        const bool legsDown = y >= 9 && y <= 11 && (legs == 0 ? (x == 3 || x == 4 || x == 10 || x == 11)
                                                                : (x == 4 || x == 5 || x == 8 || x == 9));
        const bool tail = (x == 0 && y >= 3 && y <= 7) || (x == 1 && (y == 2 || y == 8)) || (x == 1 && y == 7);
        return bx * bx + by * by <= 1.0 || hx * hx + hy * hy <= 1.0 || ear || legsDown || tail;
    };
    auto filled = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && inside(x, y); };
    return makeSprite(w, h, [&](int x, int y) -> Color {
        if (!filled(x, y)) return static_cast<Color>(0);
        const bool edge = !filled(x - 1, y) || !filled(x + 1, y) || !filled(x, y - 1) || !filled(x, y + 1);
        if (edge) return outline;
        if (round) {
            // The same face as the standing pose, moved to the middle of the round body.
            if ((x == 5 || x == 10) && y == 7) return eye;
            if ((x == 7 || x == 8) && y == 9) return nose;
            if (x >= 5 && x <= 10 && y >= 9 && y <= 12) return light;  // muzzle and chest
            return ((x + y / 2) % 3 == 0) ? stripe : fur;
        }
        if (curled) {
            if (x <= 13 && y == 4 && x >= 11) return outline;  // closed eye
            if (x >= 12 && y >= 6 && y < h - 1) return light;   // muzzle and chest
            return (x % 3 == 0) ? stripe : fur;
        }
        if (sitting) {
            if (x == 12 && y == 4) return eye;
            if (x == 13 && y == 4) return eye;
            if (x == 14 && y == 5) return nose;
            if (x >= 12 && y >= 5 && y <= 7) return light;
            if (x >= 8 && y >= 9 && y <= 10) return light;  // white chest
            return ((x + y / 2) % 3 == 0) ? stripe : fur;
        }
        if (x == 13 && y == 4) return eye;
        if (x == 12 && y == 4) return eye;
        if (x == 14 && y == 5) return nose;
        if (x >= 13 && y >= 6) return light;                   // white muzzle
        if (x >= 9 && y >= 7 && y <= 9) return light;          // white chest
        return ((x + y / 2) % 3 == 0) ? stripe : fur;
    });
}

// The engine's own cat, sitting and facing the viewer: solid black with a white chest, muzzle and paws, and
// green eyes. It is a generic cat, not a character from any game, so a game built on the engine can use it as
// it is. The left half is drawn here and mirrored; a thin grey rim is added round the shape, so the black
// silhouette shows on a black background.
Sprite engineCatSprite() {
    // k black fur, w white, g eye, p nose, '.' empty. Each row is the left half; the right half mirrors it.
    static const char* const kLeft[14] = {
        "..k....",
        "..kk...",
        "..kkkkk",
        ".kkkkkk",
        ".kkgkkk",
        ".kkkkww",
        ".kkkwwp",
        "..wwwww",
        "..kwwww",
        ".kkwwww",
        ".kkkwww",
        "kkkkwww",
        "kkkkkww",
        "kkwwwww",
    };
    const int w = 16;
    const int h = 16;
    const Color black = rgba(30, 30, 34);
    const Color white = rgba(238, 238, 236);
    const Color eye = rgba(190, 230, 150);
    const Color nose = rgba(230, 150, 160);
    const Color rim = rgba(120, 120, 130);
    // The body is 14 by 14, placed one cell in from the top-left so the rim fits around it.
    auto cell = [&](int x, int y) -> char {
        const int ix = x - 1, iy = y - 1;
        if (ix < 0 || iy < 0 || ix >= 14 || iy >= 14) return '.';
        const int col = ix < 7 ? ix : 13 - ix;
        return kLeft[iy][col];
    };
    auto filled = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && cell(x, y) != '.'; };
    return makeSprite(w, h, [&](int x, int y) -> Color {
        switch (cell(x, y)) {
            case 'k': return black;
            case 'w': return white;
            case 'g': return eye;
            case 'p': return nose;
            default: break;
        }
        const bool edge = filled(x - 1, y) || filled(x + 1, y) || filled(x, y - 1) || filled(x, y + 1);
        return edge ? rim : static_cast<Color>(0);
    });
}

// The cat bed: a white donut, seen from above.
Sprite catBedSprite() {
    const Color white = rgba(246, 246, 248);
    const Color shade = rgba(206, 206, 214);
    const Color rim = rgba(170, 170, 182);
    return makeSprite(16, 16, [=](int x, int y) -> Color {
        const double dx = x + 0.5 - 8.0;
        const double dy = y + 0.5 - 8.0;
        const double d = std::sqrt(dx * dx + dy * dy);
        if (d > 7.4 || d < 3.4) return static_cast<Color>(0);
        if (d > 6.6 || d < 4.2) return rim;
        return dy > 1.5 ? shade : white;
    });
}

Sprite noisy(int w, int h, Color base, uint32_t seed, int spread) {
    return makeSprite(w, h, [=](int x, int y) {
        int n = static_cast<int>(hash2(x, y, seed) % static_cast<uint32_t>(spread * 2 + 1)) - spread;
        return shade(base, n);
    });
}

void fill(Sprite& s, int x, int y, int w, int h, Color c) {
    for (int yy = y; yy < y + h; ++yy) {
        for (int xx = x; xx < x + w; ++xx) {
            if (xx >= 0 && yy >= 0 && xx < s.w && yy < s.h) s.pixels[static_cast<size_t>(yy) * s.w + xx] = c;
        }
    }
}

void disc(Sprite& s, int cx, int cy, int r, Color c) {
    for (int y = cy - r; y <= cy + r; ++y) {
        for (int x = cx - r; x <= cx + r; ++x) {
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) fill(s, x, y, 1, 1, c);
        }
    }
}

void outline(Sprite& s, Color c) {
    // Dark border around every opaque pixel that touches a transparent one.
    Sprite copy = s;
    for (int y = 0; y < s.h; ++y) {
        for (int x = 0; x < s.w; ++x) {
            if ((copy.pixels[static_cast<size_t>(y) * s.w + x] >> 24) != 0) continue;
            const int dx[4] = {1, -1, 0, 0};
            const int dy[4] = {0, 0, 1, -1};
            for (int k = 0; k < 4; ++k) {
                int nx = x + dx[k];
                int ny = y + dy[k];
                if (nx < 0 || ny < 0 || nx >= s.w || ny >= s.h) continue;
                if ((copy.pixels[static_cast<size_t>(ny) * s.w + nx] >> 24) != 0) {
                    s.pixels[static_cast<size_t>(y) * s.w + x] = c;
                }
            }
        }
    }
}

const Color kSkin = rgba(240, 196, 150);
const Color kDark = rgba(40, 36, 48);

Sprite person(Color shirt, Color hair, Color pants) {
    Sprite s = makeSprite(16, 16, [](int, int) { return static_cast<Color>(0); });
    fill(s, 4, 1, 8, 3, hair);
    fill(s, 4, 3, 8, 5, kSkin);
    fill(s, 6, 5, 1, 1, kDark);
    fill(s, 9, 5, 1, 1, kDark);
    fill(s, 3, 8, 10, 6, shirt);
    fill(s, 2, 8, 1, 5, kSkin);
    fill(s, 13, 8, 1, 5, kSkin);
    fill(s, 4, 14, 3, 2, pants);
    fill(s, 9, 14, 3, 2, pants);
    outline(s, kDark);
    return s;
}

// The player, front-facing. Walking is a bounce applied in the game scripts.
Sprite playerFront(Color shirt, Color hair, Color pants) {
    Sprite s = makeSprite(16, 16, [](int, int) { return static_cast<Color>(0); });
    fill(s, 4, 1, 8, 3, hair);
    fill(s, 4, 3, 8, 5, kSkin);
    fill(s, 6, 5, 1, 1, kDark);
    fill(s, 9, 5, 1, 1, kDark);
    fill(s, 3, 8, 10, 6, shirt);
    fill(s, 2, 8, 1, 5, kSkin);
    fill(s, 13, 8, 1, 5, kSkin);
    fill(s, 4, 14, 3, 2, pants);
    fill(s, 9, 14, 3, 2, pants);
    outline(s, kDark);
    return s;
}

// Soft oval under the feet.
Sprite playerShadow() {
    return makeSprite(16, 8, [](int x, int y) {
        double dx = (x - 7.5) / 7.0;
        double dy = (y - 3.5) / 3.5;
        return dx * dx + dy * dy <= 1.0 ? rgba(0, 0, 0, 90) : static_cast<Color>(0);
    });
}

// Little 12x12 item icons for the shop UI.
// The part icons, drawn as the parts look on a table, 12 by 12 pixels.

// A CPU: a square chip with gold pins on each side and a metal lid with a notched corner.
Sprite cpuIcon() {
    const Color ink = rgba(18, 18, 22);
    const Color body = rgba(44, 48, 58);
    const Color lid = rgba(196, 200, 210);
    const Color lidHi = rgba(236, 238, 244);
    const Color gold = rgba(226, 182, 70);
    return makeSprite(12, 12, [=](int x, int y) {
        const bool pinSide = (x == 0 || x == 11) && y >= 2 && y <= 9 && y % 2 == 0;
        const bool pinTop = (y == 0 || y == 11) && x >= 2 && x <= 9 && x % 2 == 0;
        if (pinSide || pinTop) return gold;
        if (x < 1 || x > 10 || y < 1 || y > 10) return static_cast<Color>(0);
        if (x == 1 || x == 10 || y == 1 || y == 10) return ink;
        if (x >= 3 && x <= 8 && y >= 3 && y <= 8) {
            if (x == 3 && y == 3) return body;   // the notch marks pin one
            if (x == 3 || y == 3) return lidHi;  // light on the top and left edges of the lid
            return lid;
        }
        return body;
    });
}

// A graphics card: a green board with two fans, a metal bracket on the right and gold contacts underneath.
Sprite gpuIcon() {
    const Color board = rgba(38, 112, 58);
    const Color fan = rgba(24, 24, 28);
    const Color blade = rgba(84, 84, 92);
    const Color hub = rgba(170, 170, 180);
    const Color bracket = rgba(190, 190, 200);
    const Color gold = rgba(226, 182, 70);
    return makeSprite(12, 12, [=](int x, int y) {
        if (x == 11 && y >= 1 && y <= 10) return bracket;
        if (y == 10 && x >= 1 && x <= 9 && x % 2 == 1) return gold;
        if (y < 2 || y > 9 || x > 10) return static_cast<Color>(0);
        for (int cx : {3, 8}) {
            const double dx = x - cx, dy = y - 5.5;
            const double d2 = dx * dx + dy * dy;
            if (d2 <= 0.8) return hub;
            if (d2 <= 6.0) return ((x + y) % 2 == 0) ? blade : fan;
        }
        return board;
    });
}

// A memory stick: a blue board with four black chips and gold fingers along the bottom edge.
Sprite ramIcon() {
    const Color board = rgba(34, 68, 140);
    const Color edge = rgba(22, 44, 96);
    const Color chip = rgba(20, 20, 24);
    const Color chipHi = rgba(70, 70, 80);
    const Color gold = rgba(226, 182, 70);
    return makeSprite(12, 12, [=](int x, int y) {
        if (x < 1 || x > 10) return static_cast<Color>(0);
        if (y >= 9) return (x % 2 == 1) ? gold : edge;
        const bool chipX = (x >= 2 && x <= 4) || (x >= 6 && x <= 8);
        const bool chipY = (y >= 2 && y <= 4) || (y >= 6 && y <= 7);
        if (chipX && chipY) return (x == 2 || x == 6) && (y == 2 || y == 6) ? chipHi : chip;
        if (x == 1 || x == 10) return edge;
        return board;
    });
}

Sprite icon(Color body, Color accent) {
    Sprite s = makeSprite(12, 12, [](int, int) { return static_cast<Color>(0); });
    fill(s, 1, 1, 10, 10, body);
    fill(s, 3, 3, 6, 6, accent);
    outline(s, kDark);
    return s;
}

}  // namespace

Art::Art() {
    // The stand-in for a missing sprite: a magenta and black checkerboard, easy to spot on screen.
    placeholder_ = makeSprite(16, 16, [](int x, int y) {
        return ((x / 4 + y / 4) % 2 == 0) ? rgba(255, 0, 255) : rgba(0, 0, 0);
    });
    const Color grassBase = rgba(96, 168, 72);
    const Color dirtBase = rgba(140, 96, 60);
    const Color woodBase = rgba(158, 110, 66);
    const Color stoneBase = rgba(150, 150, 158);

    sprites_["grass"] = noisy(16, 16, grassBase, 1, 10);
    sprites_["grass_tall"] = noisy(16, 16, shade(grassBase, -20), 2, 14);
    sprites_["dirt"] = noisy(16, 16, dirtBase, 3, 12);
    sprites_["path"] = noisy(16, 16, rgba(204, 184, 140), 4, 8);
    sprites_["sand"] = noisy(16, 16, rgba(226, 208, 150), 5, 6);
    sprites_["water"] = makeSprite(16, 16, [](int x, int y) {
        Color base = rgba(56, 120, 200);
        bool wave = ((x + y / 2) % 6) == 0;
        return wave ? shade(base, 40) : shade(base, static_cast<int>(hash2(x, y, 6) % 9) - 4);
    });
    sprites_["floor_wood"] = makeSprite(16, 16, [woodBase](int x, int y) {
        bool seam = (y % 4) == 0 || (x == 8 && (y / 4) % 2 == 0);
        return seam ? shade(woodBase, -30) : shade(woodBase, static_cast<int>(hash2(x, y, 7) % 7) - 3);
    });
    sprites_["floor_tile"] = makeSprite(16, 16, [](int x, int y) {
        bool edge = (x % 8) == 0 || (y % 8) == 0;
        return edge ? rgba(120, 124, 132) : rgba(196, 200, 206);
    });
    sprites_["wall_wood"] = makeSprite(16, 16, [woodBase](int x, int y) {
        bool plank = (x % 8) == 0;
        return plank ? shade(woodBase, -40) : shade(woodBase, static_cast<int>(hash2(x, y, 8) % 9) - 4);
    });
    sprites_["wall_brick"] = makeSprite(16, 16, [](int x, int y) {
        bool mortar = (y % 4) == 0 || ((y / 4) % 2 == 0 ? x % 8 == 0 : (x + 4) % 8 == 0);
        return mortar ? rgba(180, 176, 168) : rgba(168, 84, 64);
    });
    // Roofs are two rows of tiles that make one continuous roof, seen from the front at a slant:
    //   row 1 (the back slope):  l  u x4  n     the top edge is the outer eave
    //   row 2 (the front slope): L  v x4  N     the bottom edge is the front edge (fascia)
    // Light falls across the whole roof, so the two rows read as one surface, not two copies. The outer
    // corners get smaller as they turn away: the top corners drop at the top edge, and the bottom corners
    // shrink their front edge. The area beside a top corner, outside the roof, is drawn as grass.
    const Color roofRed = rgba(176, 70, 56);
    const Color roofDark = rgba(92, 34, 30);
    // Shingle rows: a dark seam every 4 pixels, and a tiny tone change per shingle for texture. The rows are
    // 16 pixels, a multiple of 4, so the seams carry across the join.
    auto shingles = [](int x, int y, uint32_t seed) {
        int v = 0;
        if (y % 4 == 0) v -= 7;
        const int row = y / 4;
        const int col = (x + (row % 2) * 4) / 8;
        if ((x + (row % 2) * 4) % 8 == 0) v -= 3;
        v += static_cast<int>(hash2(col, row, seed) % 3) - 1;
        return v;
    };
    // The front edge: a vertical face in shadow, with a board line every 4 pixels.
    auto front = [=](int x, int y) {
        int lift = -32 - (y - 11) * 3;
        if (x % 4 == 0) lift -= 8;
        return shade(roofRed, lift);
    };
    // The light across the roof, from the outer eave (height 0) to the front edge (height 31).
    auto slopeLift = [](int height) { return 14 - (height * 20) / 31; };
    // Back slope: the outer eave catches the light, and the surface falls off toward the ridge.
    sprites_["roof_mid_top"] = makeSprite(16, 16, [=](int x, int y) {
        if (y == 0) return shade(roofRed, 18);   // lit eave edge
        return shade(roofRed, slopeLift(y) + shingles(x, y, 21));
    });
    // Front slope: the same light carries on, down to the front edge at the bottom.
    sprites_["roof_mid_bottom"] = makeSprite(16, 16, [=](int x, int y) {
        if (y >= 11) return front(x, y);
        return shade(roofRed, slopeLift(16 + y) + shingles(x, y, 22));
    });
    // Top-left corner: the outer top edge drops by up to 4 pixels, and the lit side is on the left.
    sprites_["roof_left_end"] = makeSprite(16, 16, [=](int x, int y) {
        const int top = 4 - (x * 4) / 15;
        if (y < top) return grassBase;
        if (y == top) return roofDark;
        if (x == 0) return shade(roofRed, -30);  // outer edge
        return shade(roofRed, slopeLift(y) + 4 - (x * 12) / 15 + (y % 4 == 0 ? -7 : 0));
    });
    // Top-right corner: the same, but the far side is in shadow.
    sprites_["roof_right_end"] = makeSprite(16, 16, [=](int x, int y) {
        const int top = 4 - ((15 - x) * 4) / 15;
        if (y < top) return grassBase;
        if (y == top) return roofDark;
        if (x == 15) return shade(roofRed, -34);  // outer edge
        return shade(roofRed, slopeLift(y) - 6 - (x * 12) / 15 + (y % 4 == 0 ? -7 : 0));
    });
    // Bottom-left corner: the front edge shrinks to 1 pixel at the outside.
    sprites_["roof_left_end_low"] = makeSprite(16, 16, [=](int x, int y) {
        const int depth = 1 + (x * 4) / 15;
        if (y >= 16 - depth) return front(x, y);
        if (x == 0) return shade(roofRed, -30);  // outer edge
        return shade(roofRed, slopeLift(16 + y) + 4 - (x * 12) / 15 + (y % 4 == 0 ? -7 : 0));
    });
    // Bottom-right corner, mirrored.
    sprites_["roof_right_end_low"] = makeSprite(16, 16, [=](int x, int y) {
        const int depth = 1 + ((15 - x) * 4) / 15;
        if (y >= 16 - depth) return front(x, y);
        if (x == 15) return shade(roofRed, -34);
        return shade(roofRed, slopeLift(16 + y) - 6 - (x * 12) / 15 + (y % 4 == 0 ? -7 : 0));
    });
    // Placeholder server rack: a dark cabinet with a column of status lights.
    sprites_["server_rack"] = makeSprite(16, 16, [](int x, int y) {
        if (x < 2 || x > 13 || y < 1 || y > 14) return rgba(60, 60, 70);
        if (x == 4 && y % 3 == 0) return rgba(90, 240, 120);
        return rgba(40, 42, 52);
    });
    // Placeholder fish stall: striped awning over a wooden counter.
    sprites_["fish_stall"] = makeSprite(16, 16, [](int x, int y) {
        if (y < 6) return (x / 3) % 2 == 0 ? rgba(60, 140, 190) : rgba(240, 240, 240);
        return shade(rgba(150, 100, 60), static_cast<int>(hash2(x, y, 23) % 7) - 3);
    });
    sprites_["shop_wall"] = makeSprite(16, 16, [](int, int y) {
        bool stripe = (y % 8) < 2;
        return stripe ? rgba(40, 110, 200) : rgba(232, 236, 242, 255);
    });

    // Trees and rocks.
    {
        Sprite tree = makeSprite(32, 32, [](int, int) { return static_cast<Color>(0); });
        fill(tree, 14, 20, 4, 12, rgba(104, 70, 40));
        disc(tree, 16, 13, 12, rgba(40, 110, 50));
        disc(tree, 14, 11, 8, rgba(72, 150, 66));
        disc(tree, 19, 16, 3, rgba(56, 130, 56));
        outline(tree, kDark);
        sprites_["tree"] = tree;
    }
    {
        Sprite bush = makeSprite(16, 16, [](int, int) { return static_cast<Color>(0); });
        disc(bush, 8, 9, 6, rgba(60, 130, 60));
        disc(bush, 6, 7, 3, rgba(90, 160, 80));
        outline(bush, kDark);
        sprites_["bush"] = bush;
    }
    {
        Sprite rock = makeSprite(16, 16, [](int, int) { return static_cast<Color>(0); });
        disc(rock, 8, 9, 6, stoneBase);
        disc(rock, 6, 7, 2, shade(stoneBase, 30));
        outline(rock, kDark);
        sprites_["rock"] = rock;
    }
    {
        Sprite flower = sprites_["grass"];
        fill(flower, 5, 5, 2, 2, rgba(250, 230, 80));
        fill(flower, 10, 10, 2, 2, rgba(240, 100, 150));
        sprites_["flower"] = flower;
    }

    // Buildings and furniture (interior).
    {
        Sprite roof = noisy(32, 16, rgba(170, 60, 50), 9, 6);
        fill(roof, 0, 13, 32, 3, rgba(120, 40, 36));
        outline(roof, kDark);
        sprites_["roof"] = roof;
    }
    {
        Sprite counter = noisy(16, 16, woodBase, 10, 6);
        fill(counter, 0, 0, 16, 4, shade(woodBase, 30));
        outline(counter, kDark);
        sprites_["counter"] = counter;
    }
    {
        Sprite crate = noisy(16, 16, rgba(176, 132, 80), 11, 8);
        fill(crate, 2, 2, 12, 1, shade(woodBase, -40));
        fill(crate, 2, 13, 12, 1, shade(woodBase, -40));
        fill(crate, 7, 2, 2, 12, rgba(232, 210, 120));
        outline(crate, kDark);
        sprites_["crate"] = crate;
    }
    {
        Sprite shelf = noisy(16, 16, woodBase, 12, 5);
        fill(shelf, 0, 5, 16, 1, shade(woodBase, -40));
        fill(shelf, 0, 11, 16, 1, shade(woodBase, -40));
        outline(shelf, kDark);
        sprites_["shelf"] = shelf;
    }
    {
        Sprite bench = noisy(32, 16, woodBase, 13, 6);
        fill(bench, 0, 0, 32, 5, shade(woodBase, 20));
        outline(bench, kDark);
        sprites_["workbench"] = bench;
    }
    {
        Sprite bed = noisy(16, 32, rgba(200, 60, 70), 14, 6);
        fill(bed, 1, 1, 14, 8, rgba(240, 240, 236));
        fill(bed, 0, 0, 16, 2, rgba(120, 80, 50));
        outline(bed, kDark);
        sprites_["bed"] = bed;
    }
    {
        Sprite table = noisy(16, 16, woodBase, 15, 5);
        fill(table, 0, 0, 16, 2, shade(woodBase, 30));
        outline(table, kDark);
        sprites_["table"] = table;
    }
    {
        Sprite sofa = noisy(32, 16, rgba(70, 110, 170), 16, 6);
        fill(sofa, 0, 0, 32, 4, shade(rgba(70, 110, 170), 30));
        outline(sofa, kDark);
        sprites_["sofa"] = sofa;
    }
    {
        Sprite rug = noisy(32, 16, rgba(170, 70, 90), 17, 6);
        fill(rug, 2, 2, 28, 1, rgba(230, 200, 110));
        fill(rug, 2, 13, 28, 1, rgba(230, 200, 110));
        sprites_["rug"] = rug;
    }
    {
        Sprite plant = makeSprite(16, 16, [](int, int) { return static_cast<Color>(0); });
        fill(plant, 5, 11, 6, 5, rgba(170, 90, 60));
        disc(plant, 8, 7, 5, rgba(60, 150, 70));
        outline(plant, kDark);
        sprites_["plant"] = plant;
    }
    {
        Sprite pc = makeSprite(8, 16, [](int, int) { return static_cast<Color>(0); });
        fill(pc, 0, 0, 8, 16, rgba(44, 46, 56));
        fill(pc, 2, 2, 4, 2, rgba(90, 240, 120));
        fill(pc, 2, 6, 4, 1, rgba(80, 80, 96));
        outline(pc, kDark);
        sprites_["pc_tower"] = pc;
    }
    {
        Sprite door = noisy(16, 16, woodBase, 18, 4);
        fill(door, 4, 3, 8, 12, shade(woodBase, -30));
        fill(door, 10, 9, 2, 2, rgba(240, 210, 90));
        sprites_["door"] = door;
    }
    {
        Sprite supplier = noisy(16, 16, rgba(180, 60, 60), 19, 5);
        fill(supplier, 2, 5, 12, 6, rgba(240, 240, 240));
        outline(supplier, kDark);
        sprites_["supplier"] = supplier;
    }
    {
        Sprite spot = makeSprite(16, 16, [](int, int) { return static_cast<Color>(0); });
        disc(spot, 8, 8, 5, rgba(200, 240, 255, 110));
        disc(spot, 8, 8, 2, rgba(255, 255, 255, 160));
        sprites_["ripple"] = spot;
    }

    // Characters.
    // The secret room (secret.va): a dug-up square of dirt, the cave floor and walls, and the three objects
    // on the long table. The objects are 16x16 with a transparent background, drawn over the table.
    {
        // A hole in the grass: a dark pit, a ring of dug earth around it, and a ragged outer edge that fades
        // into the grass, so the hole blends in.
        sprites_["dirt_dug"] = makeSprite(16, 16, [=](int x, int y) {
            const int dx = x - 8;
            const int dy = y - 8;
            const int d2 = dx * dx + dy * dy;
            const int jitter = static_cast<int>(hash2(x, y, 41) % 9) - 4;
            const int near = d2 + jitter * 2;
            const int grassShade = static_cast<int>(hash2(x, y, 40) % 13) - 6;
            if (near < 5) return rgba(28, 20, 14);
            if (near < 13) return shade(rgba(64, 44, 28), grassShade);
            if (near < 24) return shade(rgba(112, 78, 50), grassShade);
            if (near < 34 && (hash2(x, y, 42) % 3) != 0) return shade(rgba(112, 78, 50), grassShade - 10);
            return shade(grassBase, grassShade);
        });
    }
    sprites_["cave_floor"] = noisy(16, 16, rgba(74, 68, 78), 31, 6);
    {
        Sprite wall = noisy(16, 16, rgba(40, 36, 44), 32, 6);
        fill(wall, 0, 5, 16, 1, shade(rgba(40, 36, 44), 14));
        fill(wall, 0, 11, 16, 1, shade(rgba(40, 36, 44), 14));
        sprites_["cave_wall"] = wall;
    }
    {
        Sprite cube = makeSprite(16, 16, [](int, int) { return rgba(0, 0, 0, 0); });
        fill(cube, 3, 3, 10, 10, rgba(214, 220, 226));
        fill(cube, 3, 3, 10, 2, rgba(240, 244, 248));
        fill(cube, 3, 11, 10, 2, rgba(150, 158, 168));
        // The heart on its face.
        fill(cube, 6, 6, 1, 1, rgba(230, 90, 140));
        fill(cube, 9, 6, 1, 1, rgba(230, 90, 140));
        fill(cube, 5, 7, 6, 2, rgba(230, 90, 140));
        fill(cube, 6, 9, 4, 1, rgba(230, 90, 140));
        fill(cube, 7, 10, 2, 1, rgba(230, 90, 140));
        outline(cube, kDark);
        sprites_["companion_cube"] = cube;
    }
    {
        // Wheatley from Portal 2: a gold sphere, with a dark visor for a face and two light eyes.
        Sprite wheatley = makeSprite(16, 16, [](int, int) { return rgba(0, 0, 0, 0); });
        disc(wheatley, 8, 8, 7, rgba(150, 108, 34));
        disc(wheatley, 8, 8, 6, rgba(236, 190, 70));
        disc(wheatley, 6, 6, 2, rgba(255, 238, 170));
        fill(wheatley, 4, 5, 9, 6, rgba(34, 38, 50));
        fill(wheatley, 5, 6, 2, 2, rgba(200, 236, 255));
        fill(wheatley, 9, 6, 2, 2, rgba(200, 236, 255));
        fill(wheatley, 6, 9, 4, 1, rgba(120, 200, 230));
        outline(wheatley, kDark);
        sprites_["wheatley"] = wheatley;
    }
    {
        Sprite cake = makeSprite(16, 16, [](int, int) { return rgba(0, 0, 0, 0); });
        fill(cake, 1, 14, 14, 1, rgba(200, 200, 210));
        fill(cake, 2, 9, 12, 5, rgba(150, 92, 52));
        fill(cake, 2, 8, 12, 2, rgba(245, 240, 236));
        fill(cake, 3, 10, 1, 2, rgba(245, 240, 236));
        fill(cake, 9, 10, 1, 2, rgba(245, 240, 236));
        fill(cake, 7, 6, 2, 2, rgba(220, 40, 50));
        outline(cake, kDark);
        sprites_["portal_cake"] = cake;
    }
    sprites_["player"] = playerFront(rgba(230, 90, 60), rgba(70, 40, 24), rgba(50, 60, 110));
    sprites_["player_shadow"] = playerShadow();
    sprites_["customer_a"] = person(rgba(90, 170, 110), rgba(230, 200, 90), rgba(60, 60, 60));
    sprites_["customer_b"] = person(rgba(160, 110, 200), rgba(40, 30, 30), rgba(90, 80, 70));
    sprites_["shopkeeper"] = person(rgba(240, 240, 240), rgba(40, 36, 30), rgba(50, 50, 60));

    // Wooden planks nailed across a door: the repair shop is boarded up until it opens.
    sprites_["planks"] = makeSprite(16, 16, [](int x, int y) {
        const bool nail = (x == 3 || x == 12) && (y == 3 || y == 12);
        if (nail) return rgba(60, 60, 64);
        if (y % 5 == 4) return rgba(70, 48, 28);  // gap between boards
        return shade(rgba(150, 100, 60), static_cast<int>(hash2(x, y, 31) % 9) - 4);
    });

    // Controller glyphs, one set per layout, named by the button's place on the pad (see Input::padBinds). Hints show
    // the button bound to their action; see Host.cpp.
    const Color xboxGreen = rgba(80, 170, 60);
    const Color xboxRed = rgba(200, 50, 50);
    const Color xboxBlue = rgba(50, 110, 210);
    const Color xboxYellow = rgba(230, 190, 40);
    const Color white = rgba(245, 245, 245);
    const Color dark = rgba(40, 36, 48);
    sprites_["glyph_xbox_a"] = roundButton(xboxGreen, white, [](int x, int y) { return letterAt(x, y, kLetterA, 3, 2); });
    sprites_["glyph_xbox_b"] = roundButton(xboxRed, white, [](int x, int y) { return letterAt(x, y, kLetterB, 3, 2); });
    sprites_["glyph_xbox_x"] = roundButton(xboxBlue, white, [](int x, int y) { return letterAt(x, y, kLetterX, 3, 2); });
    sprites_["glyph_xbox_y"] = roundButton(xboxYellow, dark, [](int x, int y) { return letterAt(x, y, kLetterY, 3, 2); });
    sprites_["glyph_xbox_lb"] = shoulderButton(kLetterL, kLetterB);
    sprites_["glyph_xbox_rb"] = shoulderButton(kLetterR, kLetterB);
    // Menu: a round button with three lines. View: a round button with two overlapping windows.
    const Color xboxGrey = rgba(70, 70, 80);
    sprites_["glyph_xbox_start"] = roundButton(xboxGrey, white, [](int x, int y) {
        return (y == 2 || y == 4 || y == 6) && x >= 2 && x <= 6;
    });
    sprites_["glyph_xbox_select"] = roundButton(xboxGrey, white, [](int x, int y) {
        const bool back = ((x == 2 || x == 5) && y >= 2 && y <= 5) || ((y == 2 || y == 5) && x >= 2 && x <= 5);
        const bool front = x >= 4 && x <= 6 && y >= 4 && y <= 6;
        return back || front;
    });
    sprites_["glyph_xbox_dpad"] = dpadGlyph();

    const Color psBlue = rgba(90, 130, 220);
    const Color psRed = rgba(220, 70, 90);
    const Color psPink = rgba(200, 90, 180);
    const Color psGreen = rgba(70, 190, 140);
    sprites_["glyph_ps_a"] = roundButton(psBlue, white, [](int x, int y) {
        return (x == y || x + y == 8) && x >= 2 && x <= 6;  // cross
    });
    sprites_["glyph_ps_b"] = roundButton(psRed, white, [](int x, int y) {
        const int d = (x - 4) * (x - 4) + (y - 4) * (y - 4);
        return d >= 6 && d <= 12;  // circle
    });
    sprites_["glyph_ps_x"] = roundButton(psPink, white, [](int x, int y) {
        return (x == 2 || x == 6 || y == 2 || y == 6) && x >= 2 && x <= 6 && y >= 2 && y <= 6;  // square
    });
    sprites_["glyph_ps_y"] = roundButton(psGreen, white, [](int x, int y) {
        // A triangle, point up, drawn pixel by pixel: its sides, then the base.
        static const int side[] = {0, 1, 2, 3};  // how far each side is from the middle, rows 2 to 5
        if (y >= 2 && y <= 5) return std::abs(x - 4) == side[y - 2];
        return y == 6 && x >= 1 && x <= 7;
    });
    sprites_["glyph_ps_lb"] = shoulderButton(kLetterL, kLetter1);
    sprites_["glyph_ps_rb"] = shoulderButton(kLetterR, kLetter1);
    // Options: the DualShock 4 has its name written on it, so "OP" on a small button. The touchpad: a wide light panel.
    sprites_["glyph_ps_start"] = smallButton([](int x, int y) {
        return letterAt(x, y, kLetterO, 1, 2) || letterAt(x, y, kLetterP, 5, 2);
    });
    sprites_["glyph_ps_select"] = makeSprite(kGlyphSize, kGlyphSize, [](int x, int y) {
        if (y < 2 || y > 6) return static_cast<Color>(0);
        if (y == 2 || y == 6 || x == 0 || x == 8) return rgba(70, 70, 80);
        return rgba(190, 190, 200);
    });
    sprites_["glyph_ps_dpad"] = dpadGlyph();

    // Carpet: a patterned rug seen from above, drawn under everything else on its tile.
    sprites_["carpet"] = makeSprite(16, 16, [](int x, int y) {
        if (x == 0 || y == 0 || x == 15 || y == 15) return rgba(214, 170, 70);
        if ((x + y) % 6 == 0) return rgba(230, 210, 120);
        return shade(rgba(150, 40, 60), static_cast<int>(hash2(x, y, 24) % 7) - 3);
    });
    // Candle: a cream candle with a flame, on a transparent tile.
    sprites_["candle"] = makeSprite(16, 16, [](int x, int y) {
        if (x >= 7 && x <= 8 && y >= 8 && y <= 13) return rgba(245, 235, 200);
        if (x >= 7 && x <= 8 && y == 6) return rgba(250, 180, 60);
        if (x == 7 && y == 7) return rgba(255, 240, 150);
        return static_cast<Color>(0);
    });

    sprites_["mars_walk1"] = marsSprite(MarsPose::Walk1);
    sprites_["mars_walk2"] = marsSprite(MarsPose::Walk2);
    sprites_["mars_sleep"] = marsSprite(MarsPose::Sleep);
    sprites_["mars_rub"] = marsSprite(MarsPose::Rub);
    sprites_["mars_idle"] = marsSprite(MarsPose::Idle);
    sprites_["engine_cat"] = engineCatSprite();
    sprites_["mars_fat"] = marsSprite(MarsPose::Round);
    sprites_["catbed"] = catBedSprite();

    // Language flags for the language screens. 24x16 each. The English flag shows the UK and the US
    // side by side, since the English text is the same for both.
    sprites_["flag_gb"] = makeSprite(24, 16, ukFlagPixel);
    sprites_["flag_us"] = makeSprite(24, 16, usFlagPixel);
    // Each flag is squeezed into its half, so both are whole: x * 2 samples the full 24-pixel flag.
    sprites_["flag_en"] = makeSprite(24, 16, [](int x, int y) {
        return x < 12 ? ukFlagPixel(x * 2, y) : usFlagPixel((x - 12) * 2, y);
    });
    // Flags for the other languages, 24x16 each. Scandinavian crosses sit off-centre, as on the flags.
    sprites_["flag_es"] = makeSprite(24, 16, [](int, int y) {
        if (y < 4 || y >= 12) return rgba(198, 11, 30);
        return rgba(255, 196, 0);
    });
    sprites_["flag_da"] = makeSprite(24, 16, [](int x, int y) {
        const bool cross = (x >= 7 && x < 9) || (y >= 7 && y < 9);
        return cross ? rgba(255, 255, 255) : rgba(198, 12, 48);
    });
    sprites_["flag_no"] = makeSprite(24, 16, [](int x, int y) {
        const bool blue = (x >= 8 && x < 10) || (y >= 7 && y < 9);
        const bool white = (x >= 6 && x < 12) || (y >= 5 && y < 11);
        if (blue) return rgba(0, 32, 91);
        if (white) return rgba(255, 255, 255);
        return rgba(186, 12, 47);
    });
    sprites_["flag_fi"] = makeSprite(24, 16, [](int x, int y) {
        const bool cross = (x >= 7 && x < 10) || (y >= 6 && y < 9);
        return cross ? rgba(0, 53, 128) : rgba(255, 255, 255);
    });
    sprites_["flag_is"] = makeSprite(24, 16, [](int x, int y) {
        const bool red = (x >= 8 && x < 10) || (y >= 7 && y < 9);
        const bool white = (x >= 7 && x < 11) || (y >= 6 && y < 10);
        if (red) return rgba(220, 30, 53);
        if (white) return rgba(255, 255, 255);
        return rgba(2, 82, 150);
    });
    sprites_["flag_sv"] = makeSprite(24, 16, [](int x, int y) {
        const bool cross = (x >= 7 && x < 10) || (y >= 6 && y < 9);
        return cross ? rgba(254, 204, 0) : rgba(0, 106, 167);
    });
    // Flags for the new languages, 24x16 each.
    sprites_["flag_lv"] = makeSprite(24, 16, [](int, int y) {
        if (y < 6 || y >= 10) return rgba(158, 48, 57);
        return rgba(255, 255, 255);
    });
    sprites_["flag_lt"] = makeSprite(24, 16, [](int, int y) {
        if (y < 5) return rgba(253, 185, 19);
        if (y < 11) return rgba(0, 106, 68);
        return rgba(193, 39, 45);
    });
    sprites_["flag_pl"] = makeSprite(24, 16, [](int, int y) {
        if (y < 8) return rgba(255, 255, 255);
        return rgba(220, 20, 60);
    });
    sprites_["flag_uk"] = makeSprite(24, 16, [](int, int y) {
        if (y < 8) return rgba(0, 91, 187);
        return rgba(255, 213, 0);
    });
    // Belarusian flag: red over green, with a white band and red ornament at the hoist.
    sprites_["flag_be"] = makeSprite(24, 16, [](int x, int y) {
        if (x < 3) {
            if ((x + y) % 4 == 0) return rgba(207, 16, 26);
            return rgba(255, 255, 255);
        }
        if (y < 11) return rgba(207, 16, 26);
        return rgba(0, 153, 79);
    });
    // Estonian flag: blue, black and white stripes.
    sprites_["flag_et"] = makeSprite(24, 16, [](int, int y) {
        if (y < 6) return rgba(0, 114, 206);
        if (y < 11) return rgba(0, 0, 0);
        return rgba(255, 255, 255);
    });
    sprites_["flag_ru"] = makeSprite(24, 16, [](int, int y) {
        if (y < 6) return rgba(255, 255, 255);
        if (y < 11) return rgba(0, 57, 166);
        return rgba(213, 43, 30);
    });

    // Item icons for the shop UI.
    sprites_["icon_cpu"] = cpuIcon();
    sprites_["icon_gpu"] = gpuIcon();
    sprites_["icon_ram"] = ramIcon();
    sprites_["icon_board"] = icon(rgba(40, 110, 60), rgba(230, 180, 60));
    sprites_["icon_psu"] = icon(rgba(70, 70, 70), rgba(220, 60, 60));
    sprites_["icon_case"] = icon(rgba(90, 90, 100), rgba(60, 200, 220));
    sprites_["icon_fish"] = icon(rgba(90, 160, 220), rgba(240, 240, 240));
    sprites_["icon_coin"] = icon(rgba(240, 200, 60), rgba(180, 130, 30));
}

const Sprite* Art::find(const std::string& name) const {
    auto it = sprites_.find(name);
    if (it != sprites_.end()) return &it->second;
    if (reported_.insert(name).second) {
        std::cerr << "warning: no sprite named '" << name << "'; drawing the placeholder\n";
    }
    return &placeholder_;
}

int Art::loadDirectory(const std::string& dir) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return 0;
    int loaded = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".png") continue;
        Sprite sprite;
        if (readPng(entry.path().string(), sprite)) {
            sprites_[entry.path().stem().string()] = std::move(sprite);
            ++loaded;
        } else {
            // A damaged or unreadable file: the generated sprite with that name (if any) stays in use.
            std::cerr << "warning: could not read " << entry.path().string() << "\n";
        }
    }
    return loaded;
}

int Art::exportAll(const std::string& dir) const {
    std::filesystem::create_directories(dir);
    int written = 0;
    for (const auto& [name, sprite] : sprites_) {
        if (writePng(dir + "/" + name + ".png", sprite.w, sprite.h, sprite.pixels)) ++written;
    }
    return written;
}

}  // namespace pv
