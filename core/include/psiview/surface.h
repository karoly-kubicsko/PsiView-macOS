// Isosurfaces of a field, how much of it they enclose, and values painted onto them.
#pragma once

#include <cstdint>
#include <vector>

#include "psiview/field.h"

namespace psiview {

struct Mesh {
    std::vector<float> positions;          // 3 per vertex (bohr)
    std::vector<float> normals;            // 3 per vertex: unit vectors out of the enclosed region
    std::vector<float> values;             // one per vertex when a second field is painted on, else empty
    std::vector<std::uint32_t> triangles;  // 3 per triangle, counter-clockwise seen from outside
    std::size_t vertex_count() const { return positions.size() / 3; }
    std::size_t triangle_count() const { return triangles.size() / 3; }
    bool empty() const { return triangles.empty(); }
};

// The surface sign * f = level of the values on a grid, around the points with sign * f >= level: marching
// cubes. The triangles of every cube configuration follow from one rule (on a face with diagonal corners
// inside, the two are kept apart), which both cubes at a face apply alike: the surface has no holes. It is
// open only where the grid ends. Vertices are shared.
Mesh marching_cubes(const std::vector<float>& f, const Grid& g, double level, double sign, const Task* task = nullptr);

// A coarse sampling of all space where the field matters. It finds the region of any isosurface, and
// relates isovalues to the share of the density they enclose.
class Survey {
public:
    // Of a slow field nothing is sampled: nothing is known of it (0, NaN, an empty box).
    explicit Survey(const Field& field, const Task* task = nullptr);

    double largest() const { return largest_; }                 // |f| on the coarse grid
    // The share (0 ... 1) of the density inside |f| = level; NaN if the field has no known integral.
    double enclosed(double level) const;
    // The isovalue that encloses the share.
    double level_for(double share) const;
    // The region where |f| reaches the level (empty: nowhere on the coarse grid).
    Box region(double level) const;
    double spacing() const { return grid_.axes[0].x; }

private:
    Grid grid_;
    std::vector<float> values_;
    std::vector<float> sorted_;                                 // |f| ascending
    std::vector<double> cumulative_;                            // integral over the points up to it
    double total_ = 0;
    double largest_ = 0;
};

struct SurfaceOptions {
    double level = 0.05;
    int max_points = 600000;                                    // of the grid
    bool refine = true;                                         // vertices moved onto the exact surface
};

struct Surface {
    Mesh positive, negative;                                    // f = +level, f = -level
    double level = 0;
    double spacing = 0;                                         // of the grid (bohr)
    bool cut = false;                                           // open where the volume ends
};

Surface compute_surface(const Field& field, const Survey& survey, const SurfaceOptions& options, const Task* task = nullptr);

// The values of `paint` at the vertices. Of a slow field most are interpolated; a sample is checked against exact values
// (`tolerance`, 1 % of the usual range of the colours of a potential). 0: every one is computed.
void paint_mesh(Mesh& mesh, const Field& paint, const Task* task = nullptr, double tolerance = 5e-4);

// Enclosed volume (bohr³) and area (bohr²) of a closed mesh.
double mesh_volume(const Mesh& mesh);
double mesh_area(const Mesh& mesh);

}  // namespace psiview
