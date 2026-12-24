// What a viewer shows, frozen for a picture: made on the thread of the viewer, drawn on any other.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "psiview/viewer.h"

namespace psiview {

struct Scene {
    Camera camera;
    Viewport view;                         // the picture is the whole of it: no panels
    Style style;
    pv_uniforms look{};                    // light, background and depth cue
    bool transparent = false;              // without a background

    // the lists of the viewer; the meshes are shared
    std::vector<pv_sphere> spheres, halos;
    std::vector<pv_cylinder> bars;
    std::vector<pv_vertex> heads;          // of the arrows: kHeadTriangles triangles each, side and base in turn
    std::vector<int> sphere_atoms, bar_bonds;
    std::vector<SurfaceLayer> surfaces;
    std::shared_ptr<const Slice> slice;
    SliceStyle slice_style;
    std::optional<SlicePlane> slice_place;
    Image slice_image;
    std::vector<pv_label> labels;
    std::vector<pv_line> lines;

    std::string title;                     // of the document
    std::vector<std::string> atom_names;   // "C1"
    std::vector<Bond> bonds;

    static constexpr int kHeadTriangles = 40;
};

// `shape`: width / height of the picture. Everything in the free part of the view is in it.
Scene freeze(const Viewer& viewer, double shape, bool transparent);

}  // namespace psiview
