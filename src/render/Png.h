#pragma once

#include <string>
#include <vector>

#include "render/Canvas.h"

namespace pv {

// Writes RGBA pixels to a PNG file. Used for screenshots and sprite export.
bool writePng(const std::string& path, int width, int height, const std::vector<Color>& pixels);

// Reads a PNG file into a sprite. Returns false if the file can't be read, or if the
// build has no PNG support (PV_HAVE_PNG undefined).
bool readPng(const std::string& path, Sprite& out);

}  // namespace pv
