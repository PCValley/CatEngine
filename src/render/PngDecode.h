#pragma once

#include <string>

#include "render/Canvas.h"

namespace pv {

// Reads a PNG without libpng, for builds that don't have it (such as the Windows cross-build). It handles every
// non-interlaced PNG of up to 8 bits a channel: grey, RGB, palette, with or without transparency. Returns false
// for anything else, and for damaged files.
bool decodePng(const std::string& path, Sprite& out);

}  // namespace pv
