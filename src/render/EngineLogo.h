#pragma once

#include "render/Art.h"
#include "render/Canvas.h"

namespace pv {

// Draws the CatEngine logo on a square canvas (270x270 design units): the engine's black and white cat on a black background, with the
// name in the gold pixel font. Used by the start-up sequence and by engine/tools/make-engine-logo.cpp, so the logo
// file and the game show the same picture.
void drawEngineLogo(Canvas& c, const Art& art);

}  // namespace pv
