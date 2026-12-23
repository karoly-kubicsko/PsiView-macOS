// The electrostatic potential of the nuclei and the electron density, in E_h/e.
#pragma once

#include <vector>

#include "psiview/field.h"

namespace psiview {

// V(r) = sum_A Z_A / |r - R_A| - integral rho(r') / |r - r'| dr', exactly for the density of Gaussian
// orbitals: rho is written once as a sum of Hermite Gaussians (McMurchie and Davidson, J. Comput. Phys. 26,
// 218 (1978)), one set for every pair of primitives, so a point costs one Boys function per pair.
class PotentialField final : public Field {
public:
    // `density`: the density matrix in the basis (row-major); `charges`: of the nuclei as the electrons see
    // them (less the core electrons of a pseudopotential).
    PotentialField(const BasisSet& basis, const std::vector<double>& density, const std::vector<Vec3>& nuclei,
                   const std::vector<double>& charges);
    double value(const Vec3& p) const override;
    double value(const Vec3& p, Vec3& gradient) const override;   // by central differences
    // Pairs that are far enough away act as point multipoles: they are summed once for every nucleus.
    double quick(const Vec3& p) const override;
    Box extent(double level) const override;

private:
    static constexpr int kOrder = 8, kMoments = (kOrder + 1) * (kOrder + 2) * (kOrder + 3) / 6, kRings = 8;
    // The pairs around a nucleus, in the order of the distance from which they act as multipoles.
    struct Site {
        Vec3 centre;
        std::size_t first[kRings + 2] = {};   // of the pairs that are far from the radius of the ring on; the last ring: never
        std::vector<double> moments;          // for every ring those of all pairs up to it
    };
    void gather();
    struct Pair {
        Vec3 centre;
        double p = 0;                  // the sum of the exponents
        double size = 0;               // a bound on its coefficients
        int l = 0;                     // the highest order of its Hermite functions
        std::size_t first = 0;         // of its coefficients
    };
    double pair_value(const Pair& q, const Vec3& r) const;
    std::vector<Pair> pairs_;
    std::vector<Site> sites_;
    std::vector<double> coefficients_;  // for t + u + v <= l, in the order of the loops over t, u, v
    std::vector<Vec3> nuclei_;
    std::vector<double> charges_;
};

// P = sum_i w_i c_i c_i^T
std::vector<double> density_matrix(int size, const std::vector<const std::vector<double>*>& orbitals,
                                   const std::vector<double>& weights);

// The Boys functions F_0(t) ... F_m(t).
void boys(int m, double t, double* f);

}  // namespace psiview
