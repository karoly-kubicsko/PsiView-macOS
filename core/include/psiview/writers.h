// Writing geometries, volumes and surfaces.
#pragma once

#include <string>
#include <vector>

#include "psiview/document.h"
#include "psiview/elements.h"
#include "psiview/surface.h"

namespace psiview {

// One geometry, or every frame of a sequence, in ångström.
std::string write_xyz(const Document& d, const std::vector<Vec3>& positions, const std::string& comment);
std::string write_xyz(const Document& d, const Sequence& s);

// A Gaussian cube file. `orbital` > 0: the file of an orbital with this number, else of a density.
std::string write_cube(const Document& d, const std::vector<Vec3>& positions, const Grid& grid, const std::vector<float>& values,
                       const std::string& title, int orbital = 0);

// Surfaces for other programs (Blender, MeshLab, 3D printing), in ångström: Wavefront OBJ with a colour at every vertex, of
// a painted surface that of its value (`paint_range`: the value of the full colour).
struct NamedMesh {
    std::string name;
    const Mesh* mesh = nullptr;
    Colour colour;
};
std::string write_obj(const std::vector<NamedMesh>& meshes, double paint_range = 0);

}  // namespace psiview
