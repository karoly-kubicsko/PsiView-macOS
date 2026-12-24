// A scene as a drawing of areas, lines and letters, sharp at every size: for PDF and SVG.
#pragma once

#include "psiview/drawing.h"
#include "psiview/parallel.h"
#include "psiview/scene.h"

namespace psiview {

// The colours are those of the ray-traced picture, with even surroundings (no soft shadows). `nodes`: of the grid on which the
// picture is looked at first.
constexpr double kDrawingNodes = 2.4e6;
Drawing draw_scene(const Scene& scene, const Task* task = nullptr, double nodes = kDrawingNodes);

// Cubic curves through a line of points, not farther than `tolerance` from any of them (P. Schneider, Graphics Gems, 1990).
// `closed`: the last point is joined to the first, smoothly.
void fit_curves(const std::vector<Point>& points, double tolerance, bool closed, Path& path);

}  // namespace psiview
