// A regular grid of points: origin + i a + j b + k c, i fastest.
#pragma once

#include <array>
#include <cstddef>

#include "psiview/math.h"

namespace psiview {

struct Grid {
    Vec3 origin;
    std::array<Vec3, 3> axes{Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}};
    std::array<int, 3> n{0, 0, 0};

    std::size_t size() const {
        return static_cast<std::size_t>(n[0]) * static_cast<std::size_t>(n[1]) * static_cast<std::size_t>(n[2]);
    }
    std::size_t index(int i, int j, int k) const {
        return (static_cast<std::size_t>(k) * static_cast<std::size_t>(n[1]) + static_cast<std::size_t>(j)) *
                   static_cast<std::size_t>(n[0]) +
               static_cast<std::size_t>(i);
    }
    Vec3 point(double i, double j, double k) const { return origin + axes[0] * i + axes[1] * j + axes[2] * k; }
    // The volume of a cell.
    double cell() const { return std::fabs(dot(axes[0], cross(axes[1], axes[2]))); }
    // The largest step along an axis.
    double spacing() const { return std::max({length(axes[0]), length(axes[1]), length(axes[2])}); }

    // A grid with equal steps along x, y and z that covers the box.
    static Grid over(const Box& box, double step) {
        Grid g;
        g.origin = box.lo;
        for (int k = 0; k < 3; ++k) {
            Vec3 a;
            a[k] = step;
            g.axes[static_cast<std::size_t>(k)] = a;
            g.n[static_cast<std::size_t>(k)] = std::max(2, static_cast<int>(std::ceil((box.hi[k] - box.lo[k]) / step - 1e-9)) + 1);
        }
        return g;
    }
};

}  // namespace psiview
