// Writes docs/engine-logo.png: the square CatEngine logo drawn by the engine itself, at 4x.
//
// Build and run from the project root (the render sources are the engine's own):
//   g++ -std=c++17 -O1 -Iengine/src engine/tools/make-engine-logo.cpp engine/src/render/*.cpp -o /tmp/make-engine-logo
//   /tmp/make-engine-logo docs/engine-logo.png
// Art needs the procedural sprites only, so no game folder is read.
#include <cstdio>
#include <vector>

#include "render/Art.h"
#include "render/Canvas.h"
#include "render/EngineLogo.h"
#include "render/Png.h"

int main(int argc, char** argv) {
    const char* out = argc > 1 ? argv[1] : "engine-logo.png";
    const int W = 270, H = 270, scale = 4;
    pv::Canvas small(W, H);
    pv::Art art;
    pv::drawEngineLogo(small, art);

    // Scale up with nearest-neighbour, so the pixel art stays crisp.
    std::vector<pv::Color> big(static_cast<size_t>(W * scale) * (H * scale));
    for (int y = 0; y < H * scale; ++y) {
        for (int x = 0; x < W * scale; ++x) {
            big[static_cast<size_t>(y) * W * scale + x] = small.pixels()[static_cast<size_t>(y / scale) * W + x / scale];
        }
    }
    if (!pv::writePng(out, W * scale, H * scale, big)) {
        std::fprintf(stderr, "could not write %s\n", out);
        return 1;
    }
    return 0;
}
