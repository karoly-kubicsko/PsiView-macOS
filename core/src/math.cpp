#include "psiview/math.h"

namespace psiview {

Eigen3 symmetric_eigen(const std::array<std::array<double, 3>, 3>& a) {
    double m[3][3], v[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    double scale = 0;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            m[i][j] = a[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            scale = std::max(scale, std::fabs(m[i][j]));
        }
    // cyclic Jacobi rotations
    for (int sweep = 0; sweep < 60; ++sweep) {
        const double off = std::fabs(m[0][1]) + std::fabs(m[0][2]) + std::fabs(m[1][2]);
        if (!(off > 1e-15 * scale)) break;
        for (int p = 0; p < 2; ++p)
            for (int q = p + 1; q < 3; ++q) {
                if (std::fabs(m[p][q]) < 1e-300) continue;
                const double theta = (m[q][q] - m[p][p]) / (2 * m[p][q]);
                const double t = (theta >= 0 ? 1.0 : -1.0) / (std::fabs(theta) + std::sqrt(theta * theta + 1));
                const double c = 1 / std::sqrt(t * t + 1), s = t * c;
                for (int k = 0; k < 3; ++k) {
                    const double x = m[k][p], y = m[k][q];
                    m[k][p] = c * x - s * y;
                    m[k][q] = s * x + c * y;
                }
                for (int k = 0; k < 3; ++k) {
                    const double x = m[p][k], y = m[q][k];
                    m[p][k] = c * x - s * y;
                    m[q][k] = s * x + c * y;
                }
                for (auto& row : v) {
                    const double x = row[p], y = row[q];
                    row[p] = c * x - s * y;
                    row[q] = s * x + c * y;
                }
            }
    }
    std::array<int, 3> order{0, 1, 2};
    std::sort(order.begin(), order.end(), [&](int i, int j) {
        return m[i][i] > m[j][j] + 1e-12 * scale || (std::fabs(m[i][i] - m[j][j]) <= 1e-12 * scale && i < j);
    });
    Eigen3 e;
    for (std::size_t k = 0; k < 3; ++k) {
        const int o = order[k];
        e.values[k] = m[o][o];
        e.vectors[k] = normalized({v[0][o], v[1][o], v[2][o]});
    }
    return e;
}

}  // namespace psiview
