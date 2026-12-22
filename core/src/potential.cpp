#include "psiview/potential.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace psiview {

namespace {

inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }

constexpr int kMaxOrder = 2 * kMaxL;

// F_m(t) on a grid of t, for Taylor expansions
struct BoysTable {
    static constexpr int kPoints = 361;       // t = 0, 0.1 ... 36
    static constexpr int kOrders = kMaxOrder + 7;
    std::vector<double> f = std::vector<double>(idx(kPoints * kOrders));
    BoysTable() {
        for (int i = 0; i < kPoints; ++i) {
            const double t = 0.1 * i, e = std::exp(-t);
            double* row = &f[idx(i * kOrders)];
            // the highest order from the series exp(-t) sum (2t)^k / ((2m+1)(2m+3)...(2m+2k+1))
            const int m = kOrders - 1;
            double term = 1.0 / (2 * m + 1), sum = term;
            for (int k = 1; k < 400 && term > 1e-18 * sum; ++k) sum += term *= 2 * t / (2 * m + 2 * k + 1);
            row[m] = e * sum;
            for (int k = m - 1; k >= 0; --k) row[k] = (2 * t * row[k + 1] + e) / (2 * k + 1);
        }
    }
};

// Hermite expansion coefficients E_t^{ij} of a product of two Gaussians along one axis.
void hermite(int la, int lb, double pa, double pb, double p, double e[kMaxL + 1][kMaxL + 1][kMaxOrder + 1]) {
    const double h = 0.5 / p;
    for (int i = 0; i <= la; ++i)
        for (int j = 0; j <= lb; ++j)
            for (int t = 0; t <= la + lb; ++t) {
                double& v = e[i][j][t];
                if (t > i + j) v = 0;
                else if (i == 0 && j == 0) v = 1;
                else if (i > 0) {
                    v = pa * (t <= i + j - 1 ? e[i - 1][j][t] : 0.0);
                    if (t > 0) v += h * e[i - 1][j][t - 1];
                    if (t + 1 <= i + j - 1) v += (t + 1) * e[i - 1][j][t + 1];
                } else {
                    v = pb * (t <= i + j - 1 ? e[i][j - 1][t] : 0.0);
                    if (t > 0) v += h * e[i][j - 1][t - 1];
                    if (t + 1 <= i + j - 1) v += (t + 1) * e[i][j - 1][t + 1];
                }
            }
}

}  // namespace

void boys(int m, double t, double* f) {
    static const BoysTable table;
    if (t < 35.9) {
        const int i = static_cast<int>(t * 10 + 0.5);
        const double d = 0.1 * i - t;          // F_m(t) = sum_k F_{m+k}(t_i) (t_i - t)^k / k!
        const double* row = &table.f[idx(i * BoysTable::kOrders)];
        f[m] = row[m] + d * (row[m + 1] + d / 2 * (row[m + 2] + d / 3 * (row[m + 3] + d / 4 * (row[m + 4] + d / 5 * (row[m + 5] + d / 6 * row[m + 6])))));
        if (m > 0) {
            const double e = std::exp(-t);
            for (int k = m - 1; k >= 0; --k) f[k] = (2 * t * f[k + 1] + e) / (2 * k + 1);
        }
    } else {
        // the asymptotic form; exp(-36) = 2e-16
        f[0] = 0.5 * std::sqrt(kPi / t);
        for (int k = 1; k <= m; ++k) f[k] = f[k - 1] * (2 * k - 1) / (2 * t);
    }
}

std::vector<double> density_matrix(int size, const std::vector<const std::vector<double>*>& orbitals,
                                   const std::vector<double>& weights) {
    const std::size_t n = idx(size);
    std::vector<double> P(n * n, 0.0);
    parallel_for(n, 8, [&](std::size_t b, std::size_t e) {
        for (std::size_t mu = b; mu < e; ++mu)
            for (std::size_t i = 0; i < orbitals.size(); ++i) {
                const std::vector<double>& c = *orbitals[i];
                const double f = weights[i] * c[mu];
                if (f == 0) continue;
                for (std::size_t nu = 0; nu < n; ++nu) P[mu * n + nu] += f * c[nu];
            }
    });
    return P;
}

PotentialField::PotentialField(const BasisSet& basis, const std::vector<double>& density, const std::vector<Vec3>& nuclei,
                               const std::vector<double>& charges)
    : nuclei_(nuclei), charges_(charges) {
    if (density.size() != idx(basis.size) * idx(basis.size) || charges.size() != nuclei.size())
        throw std::invalid_argument("the density does not match the basis");
    is_signed = true;
    slow = true;
    integral = 0;
    const std::size_t n = idx(basis.size);
    std::vector<double> cart;
    double ex[kMaxL + 1][kMaxL + 1][kMaxOrder + 1], ey[kMaxL + 1][kMaxL + 1][kMaxOrder + 1], ez[kMaxL + 1][kMaxL + 1][kMaxOrder + 1];
    for (std::size_t sa = 0; sa < basis.shells.size(); ++sa)
        for (std::size_t sb = 0; sb <= sa; ++sb) {
            const Shell &A = basis.shells[sa], &B = basis.shells[sb];
            const int na = cartesian_size(A.l), nb = cartesian_size(B.l);
            // the block of the density for the monomials of the two shells
            cart.assign(idx(na * nb), 0.0);
            const ShellTransform &ta = shell_transform(A.l, A.pure), &tb = shell_transform(B.l, B.pure);
            double largest = 0;
            for (std::size_t r = 0; r < ta.rows.size(); ++r)
                for (std::size_t c = 0; c < tb.rows.size(); ++c) {
                    const double d = (sa == sb ? 1 : 2) * density[(idx(A.first) + r) * n + idx(B.first) + c];
                    for (const auto& [i, x] : ta.rows[r])
                        for (const auto& [j, y] : tb.rows[c]) cart[idx(i * nb + j)] += d * x * y;
                }
            for (double d : cart) largest = std::max(largest, std::fabs(d));
            if (largest < 1e-12) continue;
            const double r2 = length2(A.centre - B.centre);
            const auto &pa = cartesian_powers(A.l), &pb = cartesian_powers(B.l);
            const int l = A.l + B.l;
            for (std::size_t p = 0; p < A.exponents.size(); ++p)
                for (std::size_t q = 0; q < B.exponents.size(); ++q) {
                    const double a = A.exponents[p], b = B.exponents[q], g = a + b;
                    const double k = A.coefficients[p] * B.coefficients[q] * std::exp(-a * b / g * r2) * 2 * kPi / g;
                    if (std::fabs(k) * largest < 1e-9) continue;
                    Pair pair;
                    pair.centre = (A.centre * a + B.centre * b) / g;
                    pair.p = g;
                    pair.l = l;
                    pair.first = coefficients_.size();
                    const Vec3 u = pair.centre - A.centre, v = pair.centre - B.centre;
                    hermite(A.l, B.l, u.x, v.x, g, ex);
                    hermite(A.l, B.l, u.y, v.y, g, ey);
                    hermite(A.l, B.l, u.z, v.z, g, ez);
                    for (int t = 0; t <= l; ++t)
                        for (int w = 0; w <= l - t; ++w)
                            for (int s = 0; s <= l - t - w; ++s) {
                                double sum = 0;
                                for (int i = 0; i < na; ++i)
                                    for (int j = 0; j < nb; ++j) {
                                        const double d = cart[idx(i * nb + j)];
                                        if (d == 0) continue;
                                        const auto &x = pa[idx(i)], &y = pb[idx(j)];
                                        sum += d * ex[x[0]][y[0]][t] * ey[x[1]][y[1]][w] * ez[x[2]][y[2]][s];
                                    }
                                coefficients_.push_back(k * sum);
                                pair.size = std::max(pair.size, std::fabs(k * sum));
                            }
                    pairs_.push_back(pair);
                }
        }
}

double PotentialField::value(const Vec3& r) const {
    double v = 0;
    for (std::size_t a = 0; a < nuclei_.size(); ++a) v += charges_[a] / std::max(distance(r, nuclei_[a]), 1e-6);
    double f[kMaxOrder + 1];
    // R[t][u][v] of McMurchie and Davidson for the orders n = l ... 0, flattened
    double R[(kMaxOrder + 1) * (kMaxOrder + 1) * (kMaxOrder + 1)], S[(kMaxOrder + 1) * (kMaxOrder + 1) * (kMaxOrder + 1)];
    for (const Pair& q : pairs_) {
        const Vec3 d = q.centre - r;
        const int l = q.l, w = l + 1;
        boys(l, q.p * length2(d), f);
        const double* c = &coefficients_[q.first];
        if (l == 0) {
            v -= c[0] * f[0];
            continue;
        }
        const auto at = [w](int t, int u, int s) { return idx((t * w + u) * w + s); };
        double *cur = R, *old = S;
        for (int n = l; n >= 0; --n) {
            std::swap(cur, old);
            const int top = l - n;
            cur[0] = std::pow(-2 * q.p, n) * f[n];
            for (int t = 0; t <= top; ++t)
                for (int u = 0; u <= top - t; ++u)
                    for (int s = 0; s <= top - t - u; ++s) {
                        if (t + u + s == 0) continue;
                        double x;
                        if (t > 0) x = d.x * old[at(t - 1, u, s)] + (t > 1 ? (t - 1) * old[at(t - 2, u, s)] : 0.0);
                        else if (u > 0) x = d.y * old[at(t, u - 1, s)] + (u > 1 ? (u - 1) * old[at(t, u - 2, s)] : 0.0);
                        else x = d.z * old[at(t, u, s - 1)] + (s > 1 ? (s - 1) * old[at(t, u, s - 2)] : 0.0);
                        cur[at(t, u, s)] = x;
                    }
        }
        double sum = 0;
        for (int t = 0; t <= l; ++t)
            for (int u = 0; u <= l - t; ++u)
                for (int s = 0; s <= l - t - u; ++s) sum += *c++ * cur[at(t, u, s)];
        v -= sum;
    }
    return v;
}

double PotentialField::value(const Vec3& p, Vec3& gradient) const {
    const double h = 1e-3;
    for (int k = 0; k < 3; ++k) {
        Vec3 a = p, b = p;
        a[k] += h;
        b[k] -= h;
        gradient[k] = (value(a) - value(b)) / (2 * h);
    }
    return value(p);
}

Box PotentialField::extent(double level) const {
    Box box;
    for (const Vec3& r : nuclei_) box.add(r);
    box.grow(std::min(20.0, 2 / std::max(level, 0.05) + 6));
    return box;
}

}  // namespace psiview
