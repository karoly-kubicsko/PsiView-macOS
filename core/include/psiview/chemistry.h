// The molecule as a chemist sees it: bonds, distances and angles, the orientation it is first shown in.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "psiview/document.h"

namespace psiview {

// Bonds from the distances: atoms closer than 1.25 times the sum of their covalent radii (H-H: 1.45, for the
// three-centre bonds of H₃⁺), as ΨLab. With `nearest`, an atom without a bond is joined to its nearest neighbour
// if it lies within twice that sum (a stretched molecule stays in one piece).
std::vector<Bond> find_bonds(const std::vector<Atom>& atoms, const std::vector<Vec3>& positions, bool nearest = true);

// Double, triple and aromatic bonds from the bond lengths, within the valences of the atoms. For the drawing only.
void find_bond_orders(const std::vector<Atom>& atoms, const std::vector<Vec3>& positions, std::vector<Bond>& bonds);

// In ångström and degrees. The dihedral angle has the IUPAC sign, as in ΨLab; none if three atoms lie in a line.
double measure_distance(const Vec3& a, const Vec3& b);
double measure_angle(const Vec3& a, const Vec3& b, const Vec3& c);
std::optional<double> measure_dihedral(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d);

// `x` turned and shifted onto `y` (Horn's quaternion method, least squares with weights): never a mirror image.
std::vector<Vec3> align(const std::vector<Vec3>& x, const std::vector<Vec3>& y, const std::vector<double>& weights);
// The last geometry of a sequence turned onto `anchor` (the geometry of the orbitals), then every one onto the next,
// so that the drawing shows how the molecule changes and not how its coordinates turn.
void align_sequence(std::vector<Frame>& frames, const std::vector<Atom>& atoms, const std::vector<Vec3>& anchor);

// The directions of the screen in which a molecule is first shown (ΨLab's): a planar one in its plane, others
// tilted, the heaviest atom on top.
struct Orientation {
    Vec3 centre;
    Vec3 right{1, 0, 0}, up{0, 1, 0}, toward{0, 0, 1};
    bool planar = false;
};
Orientation standard_orientation(const std::vector<Vec3>& positions, const std::vector<Atom>& atoms);
// The principal axes of the positions, the largest spread first (the planes of a slice).
Orientation principal_axes(const std::vector<Vec3>& positions);

// The electrons of the orbital sets, and the labels HOMO, LUMO+1, ... from the occupations.
void label_frontier(OrbitalSet& set);

}  // namespace psiview
