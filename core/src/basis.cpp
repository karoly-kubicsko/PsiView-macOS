#include "psiview/basis.h"

#include <cmath>
#include <stdexcept>

namespace psiview {

namespace {

inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }

double factorial(int n) {
    double r = 1;
    for (int k = 2; k <= n; ++k) r *= k;
    return r;
}

double binomial(int n, int k) {
    if (k < 0 || k > n) return 0;
    double r = 1;
    for (int i = 1; i <= k; ++i) r = r * (n - k + i) / i;
    return r;
}

double odd_factorial(int n) {  // (2n-1)!!
    double r = 1;
    for (int k = 2 * n - 1; k > 1; k -= 2) r *= k;
    return r;
}

// Index of x^i y^j z^k in the order of cartesian_powers.
int cartesian_index(int j, int k) { return (j + k) * (j + k + 1) / 2 + k; }

struct Tables {
    std::vector<std::array<int, 3>> powers[kMaxL + 1];
    ShellTransform pure[kMaxL + 1], cartesian[kMaxL + 1];

    Tables() {
        for (int l = 0; l <= kMaxL; ++l) {
            for (int s = 0; s <= l; ++s)
                for (int k = 0; k <= s; ++k) powers[l].push_back({l - s, s - k, k});
            // Cartesian components, each with the norm of x^l
            for (int c = 0; c < cartesian_size(l); ++c) {
                const auto& p = powers[l][idx(c)];
                cartesian[l].rows.push_back({{c, std::sqrt(odd_factorial(l) / (odd_factorial(p[0]) * odd_factorial(p[1]) *
                                                                               odd_factorial(p[2])))}});
            }
            // Real solid harmonics (Helgaker, Jorgensen and Olsen, Molecular Electronic-Structure Theory,
            // eqs. 6.4.47 to 6.4.50), as ΨLab
            for (int m = -l; m <= l; ++m) {
                std::vector<double> row(idx(cartesian_size(l)), 0.0);
                const int am = std::abs(m);
                const double norm = 1 / (std::pow(2.0, am) * factorial(l)) *
                                    std::sqrt(2 * factorial(l + am) * factorial(l - am) / (m == 0 ? 2.0 : 1.0));
                const int w0 = m < 0 ? 1 : 0;
                for (int t = 0; t <= (l - am) / 2; ++t)
                    for (int u = 0; u <= t; ++u)
                        for (int w = w0; w <= am; w += 2) {
                            const double c = ((t + (w - w0) / 2) % 2 ? -1.0 : 1.0) * std::pow(0.25, t) * binomial(l, t) *
                                             binomial(l - t, am + t) * binomial(t, u) * binomial(am, w);
                            const int y = 2 * u + w, z = l - 2 * t - am;
                            if (l - y - z < 0) continue;
                            row[idx(cartesian_index(y, z))] += norm * c;
                        }
                std::vector<std::pair<int, double>> sparse;
                for (int c = 0; c < cartesian_size(l); ++c)
                    if (row[idx(c)] != 0) sparse.emplace_back(c, row[idx(c)]);
                pure[l].rows.push_back(std::move(sparse));
            }
        }
    }
};

const Tables& tables() {
    static const Tables t;
    return t;
}

void check_l(int l) {
    if (l < 0 || l > kMaxL) throw std::invalid_argument("angular momentum l = " + std::to_string(l) + " is not supported");
}

}  // namespace

void BasisSet::add(Shell s) {
    check_l(s.l);
    s.first = size;
    size += s.size();
    shells.push_back(std::move(s));
}

const std::vector<std::array<int, 3>>& cartesian_powers(int l) {
    check_l(l);
    return tables().powers[l];
}

const ShellTransform& shell_transform(int l, bool pure) {
    check_l(l);
    return pure ? tables().pure[l] : tables().cartesian[l];
}

std::vector<double> normalized_coefficients(int l, const std::vector<double>& exponents,
                                            const std::vector<double>& coefficients, bool contraction) {
    check_l(l);
    std::vector<double> c(coefficients);
    // the norm of x^l exp(-a r²)
    for (std::size_t p = 0; p < c.size(); ++p)
        c[p] *= std::pow(2 * exponents[p] / kPi, 0.75) * std::pow(4 * exponents[p], 0.5 * l) / std::sqrt(odd_factorial(l));
    if (contraction) {
        double s = 0;
        for (std::size_t p = 0; p < c.size(); ++p)
            for (std::size_t q = 0; q < c.size(); ++q) {
                const double g = exponents[p] + exponents[q];
                s += c[p] * c[q] * std::pow(kPi / g, 1.5) * odd_factorial(l) / std::pow(2 * g, l);
            }
        if (s > 0)
            for (double& x : c) x /= std::sqrt(s);
    }
    return c;
}

std::vector<double> overlap_matrix(const BasisSet& basis) {
    const std::size_t n = idx(basis.size);
    std::vector<double> S(n * n, 0.0);
    std::vector<double> cart, half;
    for (std::size_t sa = 0; sa < basis.shells.size(); ++sa)
        for (std::size_t sb = 0; sb <= sa; ++sb) {
            const Shell &A = basis.shells[sa], &B = basis.shells[sb];
            const int na = cartesian_size(A.l), nb = cartesian_size(B.l);
            cart.assign(idx(na * nb), 0.0);
            const Vec3 ab = A.centre - B.centre;
            const double r2 = length2(ab);
            const auto &pa = cartesian_powers(A.l), &pb = cartesian_powers(B.l);
            for (std::size_t p = 0; p < A.exponents.size(); ++p)
                for (std::size_t q = 0; q < B.exponents.size(); ++q) {
                    const double a = A.exponents[p], b = B.exponents[q], g = a + b;
                    const double e = a * b / g * r2;
                    if (e > 80) continue;
                    const double k = A.coefficients[p] * B.coefficients[q] * std::exp(-e) * std::pow(kPi / g, 1.5);
                    const Vec3 P = (A.centre * a + B.centre * b) / g;
                    double s[3][kMaxL + 1][kMaxL + 1];
                    for (int d = 0; d < 3; ++d) {
                        const double x = P[d] - A.centre[d], y = P[d] - B.centre[d], h = 0.5 / g;
                        auto& t = s[d];
                        t[0][0] = 1;
                        for (int i = 1; i <= A.l; ++i) t[i][0] = x * t[i - 1][0] + (i > 1 ? h * (i - 1) * t[i - 2][0] : 0.0);
                        for (int j = 1; j <= B.l; ++j)
                            for (int i = 0; i <= A.l; ++i)
                                t[i][j] = y * t[i][j - 1] + (j > 1 ? h * (j - 1) * t[i][j - 2] : 0.0) +
                                          (i > 0 ? h * i * t[i - 1][j - 1] : 0.0);
                    }
                    for (int i = 0; i < na; ++i)
                        for (int j = 0; j < nb; ++j) {
                            const auto &u = pa[idx(i)], &v = pb[idx(j)];
                            cart[idx(i * nb + j)] += k * s[0][u[0]][v[0]] * s[1][u[1]][v[1]] * s[2][u[2]][v[2]];
                        }
                }
            const ShellTransform &ta = shell_transform(A.l, A.pure), &tb = shell_transform(B.l, B.pure);
            for (std::size_t r = 0; r < ta.rows.size(); ++r)
                for (std::size_t c = 0; c < tb.rows.size(); ++c) {
                    double v = 0;
                    for (const auto& [i, x] : ta.rows[r])
                        for (const auto& [j, y] : tb.rows[c]) v += x * y * cart[idx(i * nb + j)];
                    const std::size_t mu = idx(A.first) + r, nu = idx(B.first) + c;
                    S[mu * n + nu] = S[nu * n + mu] = v;
                }
        }
    return S;
}

void basis_values(const BasisSet& basis, const Vec3& p, double* values, double* gradients) {
    std::fill(values, values + basis.size, 0.0);
    if (gradients) std::fill(gradients, gradients + 3 * basis.size, 0.0);
    double px[kMaxL + 1], py[kMaxL + 1], pz[kMaxL + 1];
    for (const Shell& s : basis.shells) {
        const Vec3 d = p - s.centre;
        const double r2 = length2(d);
        double radial = 0, slope = 0;  // R(r²) and 2 dR/d(r²)
        for (std::size_t k = 0; k < s.exponents.size(); ++k) {
            const double e = s.exponents[k] * r2;
            if (e > 60) continue;
            const double g = s.coefficients[k] * std::exp(-e);
            radial += g;
            slope -= 2 * s.exponents[k] * g;
        }
        if (radial == 0 && slope == 0) continue;
        px[0] = py[0] = pz[0] = 1;
        for (int k = 1; k <= s.l; ++k) {
            px[k] = px[k - 1] * d.x;
            py[k] = py[k - 1] * d.y;
            pz[k] = pz[k - 1] * d.z;
        }
        const auto& powers = cartesian_powers(s.l);
        const ShellTransform& t = shell_transform(s.l, s.pure);
        for (std::size_t r = 0; r < t.rows.size(); ++r) {
            double v = 0;
            Vec3 g;
            for (const auto& [c, f] : t.rows[r]) {
                const auto& e = powers[idx(c)];
                const double X = px[e[0]], Y = py[e[1]], Z = pz[e[2]];
                v += f * X * Y * Z;
                if (gradients) {
                    if (e[0] > 0) g.x += f * e[0] * px[e[0] - 1] * Y * Z;
                    if (e[1] > 0) g.y += f * e[1] * X * py[e[1] - 1] * Z;
                    if (e[2] > 0) g.z += f * e[2] * X * Y * pz[e[2] - 1];
                }
            }
            const std::size_t mu = idx(s.first) + r;
            values[mu] = v * radial;
            if (gradients)
                for (int k = 0; k < 3; ++k) gradients[3 * mu + idx(k)] = g[k] * radial + v * d[k] * slope;
        }
    }
}

double shell_extent(const Shell& s, double threshold) {
    // |f| <= F r^l R(r) with F the largest value of an angular part on the unit sphere (below 3 up to l = 6)
    const auto bound = [&](double r) {
        double v = 0;
        for (std::size_t k = 0; k < s.exponents.size(); ++k)
            v += std::fabs(s.coefficients[k]) * std::exp(-s.exponents[k] * r * r);
        return 3 * v * std::pow(r, s.l);
    };
    double smallest = 1e300;
    for (double a : s.exponents) smallest = std::min(smallest, a);
    if (!(smallest > 0) || smallest > 1e299) return 0;
    // beyond the outermost maximum of r^l exp(-a r²) the bound only falls
    double lo = std::sqrt(s.l / (2 * smallest)), hi = lo + 1;
    while (bound(hi) > threshold && hi < 200) hi *= 1.4;
    if (bound(lo) <= threshold) return lo;
    for (int k = 0; k < 40; ++k) {
        const double m = 0.5 * (lo + hi);
        (bound(m) > threshold ? lo : hi) = m;
    }
    return hi;
}

}  // namespace psiview
