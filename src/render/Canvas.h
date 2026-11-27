#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pv {

// Colors are packed as 0xAARRGGBB. Alpha 0 means transparent in sprites.
using Color = uint32_t;

constexpr Color rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return (static_cast<uint32_t>(a) << 24) | (static_cast<uint32_t>(r) << 16) |
           (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
}

struct Sprite {
    int w = 0;
    int h = 0;
    std::vector<Color> pixels;  // row-major, w * h
};

// A software framebuffer. All game drawing goes through here.
class Canvas {
public:
    Canvas(int width = 480, int height = 270);

    int width() const { return width_; }
    int height() const { return height_; }
    const std::vector<Color>& pixels() const { return pixels_; }

    void clear(Color c);
    void putPixel(int x, int y, Color c);
    void fillRect(int x, int y, int w, int h, Color c);
    void strokeRect(int x, int y, int w, int h, Color c);
    // Draws a sprite at an integer scale (each sprite pixel becomes scale x scale pixels).
    void blit(const Sprite& s, int x, int y, bool flipX = false, int scale = 1);
    // Turned in quarter turns clockwise (0 to 3). Odd turns swap width and height.
    void blitTurned(const Sprite& s, int x, int y, int turns, int scale = 1);
    // Draws text with the built-in font: 5x7 (classic) or 7x10 (large). Returns the drawn width.
    int drawText(const std::string& text, int x, int y, Color c, int scale = 1);
    static int textWidth(const std::string& text, int scale = 1);
    // Chooses the font for all text drawn after this call. Off is the classic 5x7 font.
    static void setLargeFont(bool on);
    static bool largeFont();

private:
    int width_;
    int height_;
    std::vector<Color> pixels_;
};

}  // namespace pv
