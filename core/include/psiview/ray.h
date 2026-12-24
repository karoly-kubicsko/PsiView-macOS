// A picture made by following the light: slower than the graphics card, at any size, with real shadows and every translucent
// layer (as "ray" in PyMOL).
#pragma once

#include "psiview/parallel.h"
#include "psiview/scene.h"

namespace psiview {

// Pixels from the upper left corner, not premultiplied; without a background where the scene has none. `samples`: lines of
// sight through a pixel at an edge, and rays of light to any other.
Image trace_picture(const Scene& scene, int width, int height, const Task* task = nullptr, int samples = 64);

}  // namespace psiview
