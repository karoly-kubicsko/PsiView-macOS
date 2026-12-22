#include "psiview/field.h"

#include <cmath>
#include <numeric>
#include <stdexcept>

namespace psiview {

namespace {

inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }

constexpr double kNegligible = 1e-7;

// The indices i with |x0 + i h - c| <= r, within 0 ... n-1: [first, last)
std::pair<int, int> span(double x0, double h, int n, double c, double r) {
    const int a = static_cast<int>(std::ceil((c - r - x0) / h)), b = static_cast<int>(std::floor((c + r - x0) / h)) + 1;
    return {std::max(0, std::min(n, a)), std::max(0, std::min(n, b))};
}

// exp(-a (x - c)²) for every exponent (rows) and every point of an axis
struct AxisTable {
    int first = 0, last = 0;
    std::vector<double> e;      // [primitive][i - first]
    std::vector<double> d;      // x - c

    AxisTable(double x0, double h, int n, double c, double reach, const std::vector<double>& a) {
        std::tie(first, last) = span(x0, h, n, c, reach);
        const std::size_t m = idx(std::max(0, last - first));
        d.resize(m);
        e.resize(m * a.size());
        for (std::size_t i = 0; i < m; ++i) d[i] = x0 + (first + static_cast<int>(i)) * h - c;
        for (std::size_t p = 0; p < a.size(); ++p)
            for (std::size_t i = 0; i < m; ++i) e[p * m + i] = std::exp(-a[p] * d[i] * d[i]);
    }
    std::size_t size() const { return d.size(); }
};

bool along_axes(const Grid& g) {
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 3; ++k)
            if (i != k && g.axes[idx(i)][k] != 0) return false;
    return g.axes[0].x > 0 && g.axes[1].y > 0 && g.axes[2].z > 0;
}

}  // namespace

std::vector<float> Field::sample(const Grid& g, const Task* task) const {
    std::vector<float> out(g.size());
    parallel_for(idx(g.n[1]) * idx(g.n[2]), 8, [&](std::size_t b, std::size_t e) {
        check(task);
        for (std::size_t row = b; row < e; ++row) {
            const int j = static_cast<int>(row % idx(g.n[1])), k = static_cast<int>(row / idx(g.n[1]));
            for (int i = 0; i < g.n[0]; ++i) out[g.index(i, j, k)] = static_cast<float>(value(g.point(i, j, k)));
        }
    });
    return out;
}

// ------------------------------------------------------------------------------------- orbitals

OrbitalField::OrbitalField(const BasisSet& basis, const std::vector<double>& coefficients) {
    if (coefficients.size() != idx(basis.size)) throw std::invalid_argument("the coefficients do not match the basis");
    integral = 1;
    for (const Shell& s : basis.shells) {
        double largest = 0;
        for (int r = 0; r < s.size(); ++r) largest = std::max(largest, std::fabs(coefficients[idx(s.first + r)]));
        if (largest < 1e-12) continue;
        Term t;
        t.centre = s.centre;
        t.l = s.l;
        t.a = s.exponents;
        t.c = s.coefficients;
        t.poly.assign(idx(cartesian_size(s.l)), 0.0);
        const ShellTransform& T = shell_transform(s.l, s.pure);
        for (int r = 0; r < s.size(); ++r)
            for (const auto& [c, f] : T.rows[idx(r)]) t.poly[idx(c)] += f * coefficients[idx(s.first + r)];
        t.shell = s;
        for (double& c : t.shell.coefficients) c *= largest;
        t.reach = shell_extent(t.shell, kNegligible);
        terms_.push_back(std::move(t));
    }
}

double OrbitalField::value(const Vec3& p) const {
    double psi = 0;
    for (const Term& t : terms_) {
        const Vec3 d = p - t.centre;
        const double r2 = length2(d);
        if (r2 > t.reach * t.reach) continue;
        double R = 0;
        for (std::size_t k = 0; k < t.a.size(); ++k) R += t.c[k] * std::exp(-t.a[k] * r2);
        // the polynomial, by Horner's rule in x, then y: the monomials are ordered by falling powers of x
        double q = 0;
        const auto& powers = cartesian_powers(t.l);
        double px[kMaxL + 1], py[kMaxL + 1], pz[kMaxL + 1];
        px[0] = py[0] = pz[0] = 1;
        for (int k = 1; k <= t.l; ++k) {
            px[k] = px[k - 1] * d.x;
            py[k] = py[k - 1] * d.y;
            pz[k] = pz[k - 1] * d.z;
        }
        for (std::size_t c = 0; c < t.poly.size(); ++c) q += t.poly[c] * px[powers[c][0]] * py[powers[c][1]] * pz[powers[c][2]];
        psi += q * R;
    }
    return psi;
}

double OrbitalField::value(const Vec3& p, Vec3& gradient) const {
    double psi = 0;
    gradient = {};
    for (const Term& t : terms_) {
        const Vec3 d = p - t.centre;
        const double r2 = length2(d);
        if (r2 > t.reach * t.reach) continue;
        double R = 0, S = 0;
        for (std::size_t k = 0; k < t.a.size(); ++k) {
            const double g = t.c[k] * std::exp(-t.a[k] * r2);
            R += g;
            S -= 2 * t.a[k] * g;
        }
        const auto& powers = cartesian_powers(t.l);
        double px[kMaxL + 1], py[kMaxL + 1], pz[kMaxL + 1];
        px[0] = py[0] = pz[0] = 1;
        for (int k = 1; k <= t.l; ++k) {
            px[k] = px[k - 1] * d.x;
            py[k] = py[k - 1] * d.y;
            pz[k] = pz[k - 1] * d.z;
        }
        double q = 0;
        Vec3 dq;
        for (std::size_t c = 0; c < t.poly.size(); ++c) {
            const auto& e = powers[c];
            const double f = t.poly[c], X = px[e[0]], Y = py[e[1]], Z = pz[e[2]];
            q += f * X * Y * Z;
            if (e[0] > 0) dq.x += f * e[0] * px[e[0] - 1] * Y * Z;
            if (e[1] > 0) dq.y += f * e[1] * X * py[e[1] - 1] * Z;
            if (e[2] > 0) dq.z += f * e[2] * X * Y * pz[e[2] - 1];
        }
        psi += q * R;
        gradient += dq * R + d * (q * S);
    }
    return psi;
}

Box OrbitalField::extent(double level) const {
    Box box;
    for (const Term& t : terms_) {
        const double r = shell_extent(t.shell, 0.1 * level);
        if (r <= 0) continue;
        box.add(t.centre - Vec3{r, r, r});
        box.add(t.centre + Vec3{r, r, r});
    }
    return box;
}

std::vector<float> OrbitalField::sample(const Grid& g, const Task* task) const {
    if (!along_axes(g)) return Field::sample(g, task);
    // exp(-a r²) = exp(-a x²) exp(-a y²) exp(-a z²): one table per axis, then products
    struct Tables {
        AxisTable x, y, z;
    };
    std::vector<Tables> tables;
    tables.reserve(terms_.size());
    for (const Term& t : terms_)
        tables.push_back({AxisTable(g.origin.x, g.axes[0].x, g.n[0], t.centre.x, t.reach, t.a),
                          AxisTable(g.origin.y, g.axes[1].y, g.n[1], t.centre.y, t.reach, t.a),
                          AxisTable(g.origin.z, g.axes[2].z, g.n[2], t.centre.z, t.reach, t.a)});
    std::vector<float> out(g.size());
    const std::size_t nx = idx(g.n[0]), ny = idx(g.n[1]);
    parallel_for(idx(g.n[2]), 1, [&](std::size_t kb, std::size_t ke) {
        std::vector<double> plane(nx * ny), radial(nx);
        for (std::size_t k = kb; k < ke; ++k) {
            check(task);
            std::fill(plane.begin(), plane.end(), 0.0);
            for (std::size_t s = 0; s < terms_.size(); ++s) {
                const Term& t = terms_[s];
                const Tables& T = tables[s];
                if (static_cast<int>(k) < T.z.first || static_cast<int>(k) >= T.z.last || T.x.size() == 0) continue;
                const std::size_t kz = k - idx(T.z.first), mx = T.x.size(), np = t.a.size();
                const double z = T.z.d[kz], left = t.reach * t.reach - z * z;
                const auto& powers = cartesian_powers(t.l);
                double pz[kMaxL + 1];
                pz[0] = 1;
                for (int q = 1; q <= t.l; ++q) pz[q] = pz[q - 1] * z;
                for (std::size_t j = 0; j < T.y.size(); ++j) {
                    const double y = T.y.d[j];
                    if (y * y > left) continue;
                    // the points of the row within reach
                    const double w = std::sqrt(left - y * y);
                    std::size_t i0 = 0, i1 = mx;
                    while (i0 < i1 && T.x.d[i0] < -w) ++i0;
                    while (i1 > i0 && T.x.d[i1 - 1] > w) --i1;
                    if (i0 == i1) continue;
                    double* R = radial.data();
                    std::fill(R + i0, R + i1, 0.0);
                    for (std::size_t p = 0; p < np; ++p) {
                        const double f = t.c[p] * T.y.e[p * T.y.size() + j] * T.z.e[p * T.z.size() + kz];
                        if (std::fabs(f) < 1e-13) continue;
                        const double* ex = &T.x.e[p * mx];
                        for (std::size_t i = i0; i < i1; ++i) R[i] += f * ex[i];
                    }
                    // the polynomial as one in x: q[a] x^a
                    double q[kMaxL + 1] = {0, 0, 0, 0, 0, 0, 0}, py[kMaxL + 1];
                    py[0] = 1;
                    for (int e = 1; e <= t.l; ++e) py[e] = py[e - 1] * y;
                    for (std::size_t c = 0; c < t.poly.size(); ++c)
                        q[powers[c][0]] += t.poly[c] * py[powers[c][1]] * pz[powers[c][2]];
                    double* row = &plane[(idx(T.y.first) + j) * nx + idx(T.x.first)];
                    const double* dx = T.x.d.data();
                    switch (t.l) {
                        case 0:
                            for (std::size_t i = i0; i < i1; ++i) row[i] += q[0] * R[i];
                            break;
                        case 1:
                            for (std::size_t i = i0; i < i1; ++i) row[i] += (q[0] + q[1] * dx[i]) * R[i];
                            break;
                        case 2:
                            for (std::size_t i = i0; i < i1; ++i) row[i] += (q[0] + dx[i] * (q[1] + q[2] * dx[i])) * R[i];
                            break;
                        default:
                            for (std::size_t i = i0; i < i1; ++i) {
                                double v = q[t.l];
                                for (int e = t.l - 1; e >= 0; --e) v = v * dx[i] + q[e];
                                row[i] += v * R[i];
                            }
                    }
                }
            }
            float* dst = &out[k * nx * ny];
            for (std::size_t i = 0; i < plane.size(); ++i) dst[i] = static_cast<float>(plane[i]);
        }
    });
    return out;
}

// ------------------------------------------------------------------------------------- densities

DensityField::DensityField(const BasisSet& basis, const std::vector<const std::vector<double>*>& orbitals,
                           const std::vector<double>& weights)
    : basis_(basis), w_(weights), orbitals_(orbitals.size()) {
    if (weights.size() != orbitals.size()) throw std::invalid_argument("one weight per orbital is needed");
    measure = Measure::linear;
    is_signed = false;
    c_.resize(idx(basis.size) * orbitals_);
    for (std::size_t i = 0; i < orbitals_; ++i) {
        if (orbitals[i]->size() != idx(basis.size)) throw std::invalid_argument("the coefficients do not match the basis");
        for (std::size_t mu = 0; mu < idx(basis.size); ++mu) c_[mu * orbitals_ + i] = (*orbitals[i])[mu];
        integral += std::fabs(w_[i]);
        if (w_[i] < 0) is_signed = true;
    }
    if (is_signed) integral = 0;  // the integral of |rho_alpha - rho_beta| is not known beforehand
    for (const Shell& s : basis_.shells) reach_.push_back(shell_extent(s, 1e-6));
}

double DensityField::value(const Vec3& p) const {
    Vec3 unused;
    thread_local std::vector<double> phi, psi;
    phi.resize(idx(basis_.size));
    basis_values(basis_, p, phi.data());
    psi.assign(orbitals_, 0.0);
    for (std::size_t mu = 0; mu < phi.size(); ++mu) {
        if (phi[mu] == 0) continue;
        const double* c = &c_[mu * orbitals_];
        for (std::size_t i = 0; i < orbitals_; ++i) psi[i] += phi[mu] * c[i];
    }
    double rho = 0;
    for (std::size_t i = 0; i < orbitals_; ++i) rho += w_[i] * psi[i] * psi[i];
    return rho;
}

double DensityField::value(const Vec3& p, Vec3& gradient) const {
    thread_local std::vector<double> phi, dphi, psi, dpsi;
    phi.resize(idx(basis_.size));
    dphi.resize(3 * phi.size());
    basis_values(basis_, p, phi.data(), dphi.data());
    psi.assign(orbitals_, 0.0);
    dpsi.assign(3 * orbitals_, 0.0);
    for (std::size_t mu = 0; mu < phi.size(); ++mu) {
        const double f = phi[mu], x = dphi[3 * mu], y = dphi[3 * mu + 1], z = dphi[3 * mu + 2];
        if (f == 0 && x == 0 && y == 0 && z == 0) continue;
        const double* c = &c_[mu * orbitals_];
        double *gx = &dpsi[0], *gy = &dpsi[orbitals_], *gz = &dpsi[2 * orbitals_];
        for (std::size_t i = 0; i < orbitals_; ++i) {
            psi[i] += f * c[i];
            gx[i] += x * c[i];
            gy[i] += y * c[i];
            gz[i] += z * c[i];
        }
    }
    double rho = 0;
    gradient = {};
    for (std::size_t i = 0; i < orbitals_; ++i) {
        const double a = w_[i] * psi[i];
        rho += a * psi[i];
        gradient.x += 2 * a * dpsi[i];
        gradient.y += 2 * a * dpsi[orbitals_ + i];
        gradient.z += 2 * a * dpsi[2 * orbitals_ + i];
    }
    return rho;
}

Box DensityField::extent(double level) const {
    // rho < level where every orbital is below sqrt(level / electrons)
    double electrons = 0;
    for (double w : w_) electrons += std::fabs(w);
    const double amplitude = 0.3 * std::sqrt(level / std::max(1.0, electrons));
    Box box;
    for (const Shell& s : basis_.shells) {
        const double r = shell_extent(s, amplitude);
        if (r <= 0) continue;
        box.add(s.centre - Vec3{r, r, r});
        box.add(s.centre + Vec3{r, r, r});
    }
    return box;
}

std::vector<float> DensityField::sample(const Grid& g, const Task* task) const {
    if (!along_axes(g)) return Field::sample(g, task);
    struct Tables {
        AxisTable x, y, z;
    };
    std::vector<Tables> tables;
    tables.reserve(basis_.shells.size());
    for (std::size_t s = 0; s < basis_.shells.size(); ++s) {
        const Shell& b = basis_.shells[s];
        tables.push_back({AxisTable(g.origin.x, g.axes[0].x, g.n[0], b.centre.x, reach_[s], b.exponents),
                          AxisTable(g.origin.y, g.axes[1].y, g.n[1], b.centre.y, reach_[s], b.exponents),
                          AxisTable(g.origin.z, g.axes[2].z, g.n[2], b.centre.z, reach_[s], b.exponents)});
    }
    std::vector<float> out(g.size());
    const std::size_t nx = idx(g.n[0]), ny = idx(g.n[1]);
    parallel_for(ny * idx(g.n[2]), 4, [&](std::size_t rb, std::size_t re) {
        check(task);
        std::vector<double> radial(nx), phi(nx), psi(orbitals_ * nx);
        for (std::size_t row = rb; row < re; ++row) {
            const std::size_t j = row % ny, k = row / ny;
            std::fill(psi.begin(), psi.end(), 0.0);
            for (std::size_t s = 0; s < basis_.shells.size(); ++s) {
                const Shell& b = basis_.shells[s];
                const Tables& T = tables[s];
                if (static_cast<int>(k) < T.z.first || static_cast<int>(k) >= T.z.last || static_cast<int>(j) < T.y.first ||
                    static_cast<int>(j) >= T.y.last || T.x.size() == 0)
                    continue;
                const std::size_t kz = k - idx(T.z.first), jy = j - idx(T.y.first), mx = T.x.size(), x0 = idx(T.x.first);
                const double y = T.y.d[jy], z = T.z.d[kz];
                if (y * y + z * z > reach_[s] * reach_[s]) continue;
                std::fill(radial.begin(), radial.begin() + static_cast<std::ptrdiff_t>(mx), 0.0);
                for (std::size_t p = 0; p < b.exponents.size(); ++p) {
                    const double f = b.coefficients[p] * T.y.e[p * T.y.size() + jy] * T.z.e[p * T.z.size() + kz];
                    if (std::fabs(f) < 1e-13) continue;
                    const double* ex = &T.x.e[p * mx];
                    for (std::size_t i = 0; i < mx; ++i) radial[i] += f * ex[i];
                }
                double py[kMaxL + 1], pz[kMaxL + 1];
                py[0] = pz[0] = 1;
                for (int e = 1; e <= b.l; ++e) {
                    py[e] = py[e - 1] * y;
                    pz[e] = pz[e - 1] * z;
                }
                const auto& powers = cartesian_powers(b.l);
                const ShellTransform& tr = shell_transform(b.l, b.pure);
                for (std::size_t r = 0; r < tr.rows.size(); ++r) {
                    double q[kMaxL + 1] = {0, 0, 0, 0, 0, 0, 0};
                    for (const auto& [c, f] : tr.rows[r]) {
                        const auto& e = powers[idx(c)];
                        q[e[0]] += f * py[e[1]] * pz[e[2]];
                    }
                    for (std::size_t i = 0; i < mx; ++i) {
                        double v = q[b.l];
                        for (int e = b.l - 1; e >= 0; --e) v = v * T.x.d[i] + q[e];
                        phi[i] = v * radial[i];
                    }
                    const double* c = &c_[(idx(b.first) + r) * orbitals_];
                    for (std::size_t o = 0; o < orbitals_; ++o) {
                        const double f = c[o];
                        if (std::fabs(f) < 1e-12) continue;
                        double* dst = &psi[o * nx + x0];
                        for (std::size_t i = 0; i < mx; ++i) dst[i] += f * phi[i];
                    }
                }
            }
            std::fill(phi.begin(), phi.end(), 0.0);
            for (std::size_t o = 0; o < orbitals_; ++o) {
                const double* v = &psi[o * nx];
                for (std::size_t i = 0; i < nx; ++i) phi[i] += w_[o] * v[i] * v[i];
            }
            float* dst = &out[row * nx];
            for (std::size_t i = 0; i < nx; ++i) dst[i] = static_cast<float>(phi[i]);
        }
    });
    return out;
}

// ------------------------------------------------------------------------------------- hydrogen-like

namespace {

// L_k^(alpha)(x) by recurrence
double laguerre(int k, double alpha, double x) {
    if (k < 0) return 0;
    double prev = 1, cur = k == 0 ? 1 : 1 + alpha - x;
    for (int j = 1; j < k; ++j) {
        const double next = ((2 * j + 1 + alpha - x) * cur - (j + alpha) * prev) / (j + 1);
        prev = cur;
        cur = next;
    }
    return cur;
}

// The factor in R_nl(r) = N (2Zr/n)^l exp(-Zr/n) L_{n-l-1}^{(2l+1)}(2Zr/n)
double radial_norm(int n, int l, double Z) {
    double ratio = 1;  // (n-l-1)! / (n+l)!
    for (int k = n - l; k <= n + l; ++k) ratio /= k;
    return std::sqrt(std::pow(2 * Z / n, 3) * ratio / (2.0 * n));
}

}  // namespace

double HydrogenicField::radial(int n, int l, double r, double Z) {
    const double rho = 2 * Z * r / n;
    return radial_norm(n, l, Z) * std::pow(rho, l) * std::exp(-rho / 2) * laguerre(n - l - 1, 2.0 * l + 1, rho);
}

HydrogenicField::HydrogenicField(int n, int l, int m, double Z) : n_(n), l_(l), m_(m), Z_(Z) {
    if (n < 1 || l < 0 || l >= n || std::abs(m) > l || l > kMaxL || !(Z > 0))
        throw std::invalid_argument("no such hydrogen-like orbital");
    integral = 1;
    // the solid harmonics have Racah's normalisation: times sqrt((2l+1)/4pi) and the powers of 2Z/n
    norm_ = radial_norm(n, l, Z) * std::pow(2 * Z / n, l) * std::sqrt((2 * l + 1) / (4 * kPi));
}

double HydrogenicField::value(const Vec3& p) const {
    Vec3 g;
    return value(p, g);
}

double HydrogenicField::value(const Vec3& p, Vec3& gradient) const {
    const double r = length(p), rho = 2 * Z_ * r / n_;
    const double e = std::exp(-rho / 2);
    const int k = n_ - l_ - 1;
    const double L = laguerre(k, 2.0 * l_ + 1, rho), dL = -laguerre(k - 1, 2.0 * l_ + 2, rho);
    const double f = norm_ * e * L, df = norm_ * e * (dL - 0.5 * L) * 2 * Z_ / n_;   // the radial factor and df/dr
    double px[kMaxL + 1], py[kMaxL + 1], pz[kMaxL + 1];
    px[0] = py[0] = pz[0] = 1;
    for (int i = 1; i <= l_; ++i) {
        px[i] = px[i - 1] * p.x;
        py[i] = py[i - 1] * p.y;
        pz[i] = pz[i - 1] * p.z;
    }
    double q = 0;
    Vec3 dq;
    const auto& powers = cartesian_powers(l_);
    for (const auto& [c, w] : shell_transform(l_, true).rows[idx(m_ + l_)]) {
        const auto& x = powers[idx(c)];
        q += w * px[x[0]] * py[x[1]] * pz[x[2]];
        if (x[0] > 0) dq.x += w * x[0] * px[x[0] - 1] * py[x[1]] * pz[x[2]];
        if (x[1] > 0) dq.y += w * x[1] * px[x[0]] * py[x[1] - 1] * pz[x[2]];
        if (x[2] > 0) dq.z += w * x[2] * px[x[0]] * py[x[1]] * pz[x[2] - 1];
    }
    gradient = dq * f + (r > 1e-12 ? p * (q * df / r) : Vec3{});
    return q * f;
}

Box HydrogenicField::extent(double level) const {
    const double bound = std::sqrt((2 * l_ + 1) / (4 * kPi)) * (m_ == 0 ? 1.0 : 1.4143);
    const double far = (2.0 * n_ * n_ + 45.0 * n_) / Z_;
    double r = far;
    const double step = far / 4000;
    while (r > step && std::fabs(radial(n_, l_, r, Z_)) * bound < level) r -= step;
    Box b;
    b.add({-r, -r, -r});
    b.add({r, r, r});
    return b;
}

// ------------------------------------------------------------------------------------- volumes

VolumeField::VolumeField(std::shared_ptr<const Volume> volume) : v_(std::move(volume)) {
    const auto& a = v_->grid.axes;
    const double det = dot(a[0], cross(a[1], a[2]));
    if (!(std::fabs(det) > 1e-12)) throw std::invalid_argument("the axes of the volume are not independent");
    inverse_ = {cross(a[1], a[2]) / det, cross(a[2], a[0]) / det, cross(a[0], a[1]) / det};
    is_signed = v_->is_signed;
    measure = v_->kind == Volume::Kind::density ? Measure::linear : Measure::square;
    double s = 0;
    for (float x : v_->values) s += measure == Measure::linear ? std::fabs(x) : static_cast<double>(x) * x;
    integral = s * v_->grid.cell();
}

double VolumeField::interpolate(const Vec3& p, Vec3* gradient) const {
    const Grid& g = v_->grid;
    const Vec3 d = p - g.origin;
    int base[3];
    double w[3][4], dw[3][4];
    for (int k = 0; k < 3; ++k) {
        double u = dot(inverse_[idx(k)], d);
        const int n = g.n[idx(k)];
        if (u < -1e-9 || u > n - 1 + 1e-9) {
            if (gradient) *gradient = {};
            return 0;
        }
        u = clamp(u, 0, n - 1);
        base[k] = std::min(static_cast<int>(u), std::max(0, n - 2));
        const double t = u - base[k], t2 = t * t, t3 = t2 * t;
        w[k][0] = 0.5 * (-t3 + 2 * t2 - t);
        w[k][1] = 0.5 * (3 * t3 - 5 * t2 + 2);
        w[k][2] = 0.5 * (-3 * t3 + 4 * t2 + t);
        w[k][3] = 0.5 * (t3 - t2);
        dw[k][0] = 0.5 * (-3 * t2 + 4 * t - 1);
        dw[k][1] = 0.5 * (9 * t2 - 10 * t);
        dw[k][2] = 0.5 * (-9 * t2 + 8 * t + 1);
        dw[k][3] = 0.5 * (3 * t2 - 2 * t);
    }
    double v = 0, du[3] = {0, 0, 0};
    for (int c = 0; c < 4; ++c) {
        const int k = std::max(0, std::min(g.n[2] - 1, base[2] + c - 1));
        for (int b = 0; b < 4; ++b) {
            const int j = std::max(0, std::min(g.n[1] - 1, base[1] + b - 1));
            double row = 0, drow = 0;
            for (int a = 0; a < 4; ++a) {
                const int i = std::max(0, std::min(g.n[0] - 1, base[0] + a - 1));
                const double f = v_->values[g.index(i, j, k)];
                row += w[0][a] * f;
                drow += dw[0][a] * f;
            }
            v += row * w[1][b] * w[2][c];
            du[0] += drow * w[1][b] * w[2][c];
            du[1] += row * dw[1][b] * w[2][c];
            du[2] += row * w[1][b] * dw[2][c];
        }
    }
    if (gradient) *gradient = inverse_[0] * du[0] + inverse_[1] * du[1] + inverse_[2] * du[2];
    return v;
}

double VolumeField::value(const Vec3& p) const { return interpolate(p, nullptr); }
double VolumeField::value(const Vec3& p, Vec3& gradient) const { return interpolate(p, &gradient); }

Box VolumeField::extent(double) const {
    Box b;
    const Grid& g = v_->grid;
    for (int c = 0; c < 8; ++c) b.add(g.point(c & 1 ? g.n[0] - 1 : 0, c & 2 ? g.n[1] - 1 : 0, c & 4 ? g.n[2] - 1 : 0));
    return b;
}

}  // namespace psiview
