// Functions of a point in space that can be drawn: orbitals, densities, hydrogen-like orbitals, volumes.
#pragma once

#include <memory>
#include <vector>

#include "psiview/basis.h"
#include "psiview/document.h"
#include "psiview/grid.h"
#include "psiview/math.h"
#include "psiview/parallel.h"

namespace psiview {

class Field {
public:
    virtual ~Field() = default;

    // The value, and the value with its gradient. Safe to call from several threads.
    virtual double value(const Vec3& p) const = 0;
    virtual double value(const Vec3& p, Vec3& gradient) const = 0;
    // The same for drawing: of a slow field with an error below about 1e-6, but faster.
    virtual double quick(const Vec3& p) const { return value(p); }

    // A box outside which the absolute value stays below `level` (generous).
    virtual Box extent(double level) const = 0;

    // The values at the points of a grid.
    virtual std::vector<float> sample(const Grid& g, const Task* task = nullptr) const;

    // Drawn as +c and -c?
    bool is_signed = true;
    // Smooth away from the nuclei and slow to compute: painted onto a surface by interpolation.
    bool slow = false;
    // What the isosurfaces enclose: the integral over all space of f² (an orbital: 1), or of |f| for a
    // density (the number of electrons); 0 if unknown.
    enum class Measure { square, linear };
    Measure measure = Measure::square;
    double integral = 0;
};

// psi = sum c_mu phi_mu
class OrbitalField final : public Field {
public:
    OrbitalField(const BasisSet& basis, const std::vector<double>& coefficients);
    double value(const Vec3& p) const override;
    double value(const Vec3& p, Vec3& gradient) const override;
    Box extent(double level) const override;
    std::vector<float> sample(const Grid& g, const Task* task) const override;

private:
    struct Term {
        Vec3 centre;
        int l = 0;
        double reach = 0;                  // beyond it the term is below 1e-7
        std::vector<double> a, c;          // the primitives
        std::vector<double> poly;          // coefficients of the monomials (order of cartesian_powers)
        Shell shell;                       // for the extent, scaled by the largest coefficient
    };
    std::vector<Term> terms_;
};

// rho = sum w_i |psi_i|²; the spin density with negative weights for the beta orbitals.
class DensityField final : public Field {
public:
    DensityField(const BasisSet& basis, const std::vector<const std::vector<double>*>& orbitals,
                 const std::vector<double>& weights);
    double value(const Vec3& p) const override;
    double value(const Vec3& p, Vec3& gradient) const override;
    Box extent(double level) const override;
    std::vector<float> sample(const Grid& g, const Task* task) const override;

private:
    BasisSet basis_;
    std::vector<double> reach_;            // of every shell
    std::vector<double> c_;                // [function][orbital]
    std::vector<double> w_;
    std::size_t orbitals_ = 0;
};

// The real eigenfunctions of one electron in the field of a nucleus of charge Z at the origin.
class HydrogenicField final : public Field {
public:
    HydrogenicField(int n, int l, int m, double Z);
    double value(const Vec3& p) const override;
    double value(const Vec3& p, Vec3& gradient) const override;
    Box extent(double level) const override;

    static double energy(int n, double Z) { return -0.5 * Z * Z / (n * n); }
    // R_nl(r)
    static double radial(int n, int l, double r, double Z);

private:
    int n_, l_, m_;
    double Z_, norm_;
};

// Values given on a grid, interpolated with cubic polynomials (Catmull-Rom); zero outside the grid.
class VolumeField final : public Field {
public:
    explicit VolumeField(std::shared_ptr<const Volume> volume);
    double value(const Vec3& p) const override;
    double value(const Vec3& p, Vec3& gradient) const override;
    Box extent(double level) const override;
    const Volume& volume() const { return *v_; }

private:
    double interpolate(const Vec3& p, Vec3* gradient) const;
    std::shared_ptr<const Volume> v_;
    std::array<Vec3, 3> inverse_;          // rows of the inverse of the axes: index = inverse · (p - origin)
};

}  // namespace psiview
