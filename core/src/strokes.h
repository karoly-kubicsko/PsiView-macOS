// The lines of a drawing: those of surfaces in the mesh style, and the contours of a slice. Private to vector.cpp.
#pragma once

#include <vector>

#include "psiview/drawing.h"
#include "psiview/parallel.h"
#include "psiview/trace.h"

namespace psiview {

std::vector<Shape> mesh_lines(const Scene& scene, const Tracer& tracer, const Task* task);
std::vector<Shape> slice_lines(const Scene& scene, const Tracer& tracer, const Task* task);

// Pieces of lines between numbered points, put together to lines as long as possible; a closed one ends with its first point.
std::vector<std::vector<std::uint32_t>> join(const std::vector<std::array<std::uint32_t, 2>>& pieces, std::size_t points);

}  // namespace psiview
