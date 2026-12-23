// A field on a plane: values, a coloured picture with contour lines.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "psiview/elements.h"
#include "psiview/field.h"

namespace psiview {

struct SlicePlane {
    Vec3 centre;
    Vec3 right{1, 0, 0}, up{0, 1, 0};    // unit vectors, perpendicular
    double half_width = 5;               // bohr from the centre to an edge
    Vec3 normal() const { return cross(right, up); }
};

struct Slice {
    SlicePlane plane;
    int size = 0;                        // points along an edge
    std::vector<float> values;           // row by row from the top left corner
    double largest = 0;                  // |f|
    bool is_signed = true;
};

Slice compute_slice(const Field& field, const SlicePlane& plane, int size, const Task* task = nullptr);

struct SliceStyle {
    double level = 0.05;                 // contour lines at ±level · 2^k (k = -2 ... 5), the one at the level bolder
    bool contours = true;
    bool fill = true;
    double opacity = 0.92;
    Colour positive{0.18f, 0.45f, 0.95f}, negative{0.93f, 0.30f, 0.22f};
    bool dark = false;                   // on a dark background
};

struct Image {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;      // not premultiplied, from the top left corner
};

Image draw_slice(const Slice& slice, const SliceStyle& style);
// The parts of that picture: the fill where the function has the value v, with its opacity; the colour of a contour line on it
// and of its frame.
Colour slice_fill(double v, const SliceStyle& style, double& opacity);
Colour slice_line(double v, const SliceStyle& style);
Colour slice_ink(const SliceStyle& style);
// Why a slice is empty, as text for the user; "" if there are contour lines in it.
std::string slice_note(const Slice& slice, double level);

// A colour scale for values painted onto a surface: red (negative) over white to blue (positive), as is usual for
// electrostatic potentials; t from -1 to 1.
Colour potential_colour(double t);

}  // namespace psiview
