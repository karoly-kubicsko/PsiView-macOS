// Contracted Gaussian shells and their values, gradients and overlaps.
//
// A shell carries contraction coefficients that include all normalisation, in ΨLab's convention: the
// coefficient of a primitive multiplies x^l exp(-a r²) with its norm, and the functions of the shell are
// the real solid harmonics m = -l ... l (Racah normalisation, no Condon-Shortley phase), or the normalised
// Cartesian components xx, xy, xz, yy, yz, zz, ... for a Cartesian shell. The readers bring the orders and
// signs of the other formats into this one.
#pragma once

#include <array>
#include <string>
#include <utility>
#include <vector>

#include "psiview/math.h"

namespace psiview {

constexpr int kMaxL = 6;  // up to i functions

struct Shell {
    int l = 0;
    int atom = -1;                      // -1: not on an atom
    Vec3 centre;                        // bohr
    std::vector<double> exponents;
    std::vector<double> coefficients;
    bool pure = true;                   // false: Cartesian functions
    int first = 0;                      // its first basis function

    int size() const { return pure ? 2 * l + 1 : (l + 1) * (l + 2) / 2; }
};

struct BasisSet {
    std::string name;
    std::vector<Shell> shells;
    int size = 0;                       // number of functions
    bool empty() const { return shells.empty(); }
    // Appends a shell and numbers its functions.
    void add(Shell s);
};

inline int cartesian_size(int l) { return (l + 1) * (l + 2) / 2; }

// The exponents (i, j, k) of x^i y^j z^k in the order of the Cartesian functions:
// (l,0,0), (l-1,1,0), (l-1,0,1), (l-2,2,0), ... (0,0,l).
const std::vector<std::array<int, 3>>& cartesian_powers(int l);

// The functions of a shell in terms of the monomials: function r = sum_c T[r][c] monomial_c.
struct ShellTransform {
    std::vector<std::vector<std::pair<int, double>>> rows;
};
const ShellTransform& shell_transform(int l, bool pure);

// Coefficients for normalised primitives (the convention of basis-set files) -> with the norms of the
// primitives; and, with `contraction`, scaled so that the contracted function has norm 1.
std::vector<double> normalized_coefficients(int l, const std::vector<double>& exponents,
                                            const std::vector<double>& coefficients, bool contraction = true);

// The overlap matrix (row-major, size²).
std::vector<double> overlap_matrix(const BasisSet& basis);

// Values of the basis functions; `gradients` (3 per function) may be null.
void basis_values(const BasisSet& basis, const Vec3& p, double* values, double* gradients = nullptr);

// The radius beyond which every function of the shell is smaller than `threshold`.
double shell_extent(const Shell& s, double threshold);

}  // namespace psiview
