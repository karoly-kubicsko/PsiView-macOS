// The Gaussian functions: norms, overlaps, gradients, orders.
#include <numeric>

#include "check.h"
#include "psiview/basis.h"
#include "psiview/readers.h"

using namespace psiview;

namespace {

Shell shell(int l, bool pure, const Vec3& at, std::vector<double> a, std::vector<double> c) {
    Shell s;
    s.l = l;
    s.pure = pure;
    s.centre = at;
    s.exponents = a;
    s.coefficients = normalized_coefficients(l, a, c);
    return s;
}

}  // namespace

TEST(every_function_has_norm_one) {
    for (int l = 0; l <= kMaxL; ++l)
        for (bool pure : {true, false}) {
            BasisSet b;
            b.add(shell(l, pure, {0.1, -0.2, 0.3}, {1.3, 0.4}, {0.3, 0.8}));
            CHECK_EQ(b.size, pure ? 2 * l + 1 : (l + 1) * (l + 2) / 2);
            const std::vector<double> S = overlap_matrix(b);
            const std::size_t n = static_cast<std::size_t>(b.size);
            for (std::size_t i = 0; i < n; ++i) CHECK_NEAR(S[i * n + i], 1, 1e-12);
            // solid harmonics are orthogonal
            if (pure)
                for (std::size_t i = 0; i < n; ++i)
                    for (std::size_t j = 0; j < i; ++j) CHECK_NEAR(S[i * n + j], 0, 1e-12);
        }
}

TEST(overlaps_agree_with_quadrature) {
    // two shells of different centres, integrated on a grid (the trapezoidal rule is exact to rounding for Gaussians)
    BasisSet b;
    b.add(shell(2, true, {0, 0, 0}, {0.9}, {1}));
    b.add(shell(3, true, {0.7, -0.4, 0.5}, {0.8}, {1}));
    b.add(shell(1, false, {-0.3, 0.6, 0.2}, {0.5}, {1}));
    b.add(shell(2, false, {0.2, 0.1, -0.8}, {0.7}, {1}));
    const std::size_t n = static_cast<std::size_t>(b.size);
    const std::vector<double> S = overlap_matrix(b);
    std::vector<double> Q(n * n, 0.0), v(n);
    const double h = 0.3;
    for (double x = -7; x <= 7; x += h)
        for (double y = -7; y <= 7; y += h)
            for (double z = -7; z <= 7; z += h) {
                basis_values(b, {x, y, z}, v.data());
                for (std::size_t i = 0; i < n; ++i)
                    for (std::size_t j = 0; j <= i; ++j) Q[i * n + j] += v[i] * v[j] * h * h * h;
            }
    double worst = 0;
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j <= i; ++j) worst = std::max(worst, std::fabs(Q[i * n + j] - S[i * n + j]));
    CHECK_NEAR(worst, 0, 1e-6);
}

TEST(gradients_agree_with_differences) {
    BasisSet b;
    for (int l = 0; l <= 4; ++l) b.add(shell(l, l % 2 == 0, {0.1 * l, 0, -0.1}, {1.1, 0.35}, {0.4, 0.7}));
    const std::size_t n = static_cast<std::size_t>(b.size);
    std::vector<double> v(n), g(3 * n), up(n), down(n);
    const Vec3 p{0.6, -0.5, 0.8};
    basis_values(b, p, v.data(), g.data());
    for (int k = 0; k < 3; ++k) {
        Vec3 a = p, c = p;
        a[k] += 1e-5;
        c[k] -= 1e-5;
        basis_values(b, a, up.data());
        basis_values(b, c, down.data());
        for (std::size_t i = 0; i < n; ++i) CHECK_NEAR(g[3 * i + static_cast<std::size_t>(k)], (up[i] - down[i]) / 2e-5, 1e-8);
    }
}

TEST(orders_of_the_functions) {
    // d: 0, +1, -1, +2, -2 -> places in -2 ... 2
    CHECK(molden_order(2, true).place == (std::vector<int>{2, 3, 1, 4, 0}));
    CHECK(molden_order(1, true).place == (std::vector<int>{2, 0, 1}));
    // xx yy zz xy xz yz -> xx xy xz yy yz zz
    CHECK(molden_order(2, false).place == (std::vector<int>{0, 3, 5, 1, 2, 4}));
    // every order is a permutation
    for (int l = 0; l <= kMaxL; ++l)
        for (bool pure : {true, false})
            for (bool gaussian : {true, false}) {
                std::vector<int> p = molden_order(l, pure, gaussian).place;
                std::sort(p.begin(), p.end());
                std::vector<int> q(static_cast<std::size_t>(pure ? 2 * l + 1 : cartesian_size(l)));
                std::iota(q.begin(), q.end(), 0);
                CHECK(p == q);
            }
}

TEST(extent_bounds_the_functions) {
    const Shell s = shell(2, true, {}, {3.0, 0.15}, {0.5, 0.6});
    const double r = shell_extent(s, 1e-4);
    BasisSet b;
    b.add(s);
    double v[5];
    for (double t = r; t < r + 6; t += 0.25)
        for (const Vec3& u : {Vec3{1, 0, 0}, Vec3{0, 0, 1}, normalized({1, 1, 0}), normalized({1, 1, 1})}) {
            basis_values(b, u * t, v);
            for (double x : v) CHECK(std::fabs(x) <= 1e-4);
        }
    CHECK(r < 12);
}

TEST_MAIN
