#include "render/EngineLogo.h"

#include <string>

namespace pv {

void drawEngineLogo(Canvas& c, const Art& art) {
    const int W = c.width();
    const int H = c.height();
    const int ground = H * 3 / 4;  // the line the cat stands on
    auto rgb = [](int r, int g, int b) { return rgba(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b), 255); };

    c.clear(rgb(0, 0, 0));

    // Mars, with the texture from the game's art.
    if (const Sprite* cat = art.find("mars_idle")) {
        const int scale = 6;
        const int x = W / 2 - cat->w * scale / 2;
        const int y = ground - cat->h * scale;
        c.blit(*cat, x, y, false, scale);
    }

    // The name, in the same gold pixel font and size as the game's title.
    const std::string name = "CATENGINE";
    c.drawText(name, (W - Canvas::textWidth(name, 3)) / 2, H / 5, rgb(255, 220, 120), 3);
}

}  // namespace pv
