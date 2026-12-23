#include "psiview/chemistry.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <numeric>
#include <set>
#include <unordered_map>

#include "psiview/elements.h"

namespace psiview {

namespace {

inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }

// The positions sorted into cubes of the given width, for the search of neighbours.
class Cells {
public:
    Cells(const std::vector<Vec3>& p, double width) : p_(p), w_(width) {
        for (std::size_t i = 0; i < p.size(); ++i) cells_[key(p[i])].push_back(static_cast<int>(i));
    }
    template <class F>
    void near(std::size_t i, F&& f) const {
        const auto k = key(p_[i]);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                for (int z = -1; z <= 1; ++z) {
                    const auto it = cells_.find({k[0] + x, k[1] + y, k[2] + z});
                    if (it == cells_.end()) continue;
                    for (int j : it->second) f(j);
                }
    }

private:
    std::array<int, 3> key(const Vec3& r) const {
        std::array<int, 3> k{};
        for (int d = 0; d < 3; ++d) k[idx(d)] = static_cast<int>(std::floor(clamp(r[d] / w_, -1e8, 1e8)));
        return k;
    }
    const std::vector<Vec3>& p_;
    double w_;
    std::map<std::array<int, 3>, std::vector<int>> cells_;
};

double bond_limit(int za, int zb) {
    const double factor = za == 1 && zb == 1 ? 1.45 : 1.25;
    return factor * (covalent_radius(za) + covalent_radius(zb)) / kBohrInAngstrom;
}

// Bonds a neutral atom usually forms (0: metals and others, drawn with single bonds only)
int valence(int Z, int neighbours) {
    switch (Z) {
        case 1: case 9: return 1;
        case 5: return 3;
        case 6: case 14: case 32: return 4;
        case 7: return neighbours >= 4 ? 4 : (neighbours == 3 ? 4 : 3);   // nitro groups, amides: up to 4
        case 8: return 2;
        case 15: return 5;
        case 16: case 34: return 6;
        case 17: case 35: case 53: return neighbours > 1 ? 7 : 1;
        default: return 0;
    }
}

// The radii of double and triple bonds in Å (Pyykkö and Atsumi 2009); 0: none
double double_radius(int Z) {
    switch (Z) {
        case 5: return 0.78;
        case 6: return 0.67;
        case 7: return 0.60;
        case 8: return 0.57;
        case 14: return 1.07;
        case 15: return 1.02;
        case 16: return 0.94;
        case 34: return 1.07;
        default: return 0;
    }
}
// The length of a single bond in Å; that between two oxygen atoms (peroxides) is much longer than their radii say.
double single_length(int za, int zb) { return za == 8 && zb == 8 ? 1.40 : covalent_radius(za) + covalent_radius(zb); }

double triple_radius(int Z) {
    switch (Z) {
        case 6: return 0.60;
        case 7: return 0.54;
        case 8: return 0.53;
        case 15: return 0.94;
        default: return 0;
    }
}

}  // namespace

std::vector<Bond> find_bonds(const std::vector<Atom>& atoms, const std::vector<Vec3>& p, bool nearest) {
    std::vector<Bond> bonds;
    const std::size_t n = std::min(atoms.size(), p.size());
    if (n < 2) return bonds;
    double widest = 0;
    for (std::size_t i = 0; i < n; ++i) widest = std::max(widest, covalent_radius(atoms[i].Z));
    const Cells cells(p, std::max(1.0, 1.45 * 2 * widest / kBohrInAngstrom));
    std::vector<char> bonded(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        if (atoms[i].Z == 0) continue;
        cells.near(i, [&](int j) {
            if (idx(j) <= i || atoms[idx(j)].Z == 0) return;
            const double d = distance(p[i], p[idx(j)]);
            if (d < bond_limit(atoms[i].Z, atoms[idx(j)].Z) && d > 0.3) {
                bonds.push_back({static_cast<int>(i), j, 1});
                bonded[i] = bonded[idx(j)] = 1;
            }
        });
    }
    if (nearest && n <= 400)
        for (std::size_t i = 0; i < n; ++i) {
            if (bonded[i] || atoms[i].Z == 0) continue;
            int best = -1;
            double shortest = 1e300;
            for (std::size_t j = 0; j < n; ++j) {
                if (j == i || atoms[j].Z == 0) continue;
                const double d = distance(p[i], p[j]);
                if (d < shortest) {
                    shortest = d;
                    best = static_cast<int>(j);
                }
            }
            if (best < 0 || shortest > 2 * (covalent_radius(atoms[i].Z) + covalent_radius(atoms[idx(best)].Z)) / kBohrInAngstrom)
                continue;
            const Bond b{std::min(static_cast<int>(i), best), std::max(static_cast<int>(i), best), 1};
            if (std::find(bonds.begin(), bonds.end(), b) == bonds.end()) bonds.push_back(b);
            bonded[i] = bonded[idx(best)] = 1;
        }
    std::sort(bonds.begin(), bonds.end(), [](const Bond& x, const Bond& y) { return x.a != y.a ? x.a < y.a : x.b < y.b; });
    return bonds;
}

void find_bond_orders(const std::vector<Atom>& atoms, const std::vector<Vec3>& p, std::vector<Bond>& bonds) {
    const std::size_t n = atoms.size();
    std::vector<std::vector<std::pair<int, int>>> neighbours(n);   // atom, bond
    for (std::size_t b = 0; b < bonds.size(); ++b) {
        bonds[b].order = 1;
        neighbours[idx(bonds[b].a)].emplace_back(bonds[b].b, static_cast<int>(b));
        neighbours[idx(bonds[b].b)].emplace_back(bonds[b].a, static_cast<int>(b));
    }
    const auto length_of = [&](int b) { return distance(p[idx(bonds[idx(b)].a)], p[idx(bonds[idx(b)].b)]) * kBohrInAngstrom; };
    std::vector<int> free(n);
    for (std::size_t i = 0; i < n; ++i) {
        const int c = static_cast<int>(neighbours[i].size());
        free[i] = valence(atoms[i].Z, c) - c;
        // the middle nitrogen of N₂O and of azides is linear and has four bonds
        if (atoms[i].Z == 7 && c == 2 && measure_angle(p[idx(neighbours[i][0].first)], p[i], p[idx(neighbours[i][1].first)]) > 165) free[i] = 2;
    }

    // aromatic rings: planar rings of five or six atoms of C, N, O, S whose bonds are all between a single
    // and a double bond
    const auto ring_atom = [&](int i) {
        const int Z = atoms[idx(i)].Z;
        const std::size_t c = neighbours[idx(i)].size();
        return (Z == 6 && c == 3) || (Z == 7 && (c == 2 || c == 3)) || ((Z == 8 || Z == 16) && c == 2);
    };
    std::vector<char> aromatic(n, 0);
    std::set<std::vector<int>> seen;
    for (std::size_t s = 0; s < n && n <= 20000; ++s) {
        if (!ring_atom(static_cast<int>(s))) continue;
        std::vector<int> path{static_cast<int>(s)}, path_bonds;
        const auto close = [&](int last_bond) {
            std::vector<int> key = path;
            std::sort(key.begin(), key.end());
            if (!seen.insert(key).second) return;
            path_bonds.push_back(last_bond);
            Vec3 c;
            for (int i : path) c += p[idx(i)] / static_cast<double>(path.size());
            std::vector<Vec3> ring;
            for (int i : path) ring.push_back(p[idx(i)]);
            const Orientation axes = principal_axes(ring);
            double off = 0, lo = 1e9, hi = 0;
            for (const Vec3& r : ring) off = std::max(off, std::fabs(dot(r - c, axes.toward)));
            for (int b : path_bonds) {
                const int za = atoms[idx(bonds[idx(b)].a)].Z, zb = atoms[idx(bonds[idx(b)].b)].Z;
                const double single = single_length(za, zb), twofold = double_radius(za) + double_radius(zb);
                const double x = (single - length_of(b)) / std::max(single - twofold, 0.05);   // 0 single ... 1 double
                lo = std::min(lo, x);
                hi = std::max(hi, x);
            }
            if (off < 0.25 && lo > (path.size() == 5 ? 0.0 : 0.2) && hi < 1.0)
                for (std::size_t k = 0; k < path.size(); ++k) {
                    aromatic[idx(path[k])] = 1;
                    bonds[idx(path_bonds[k])].order = 4;
                }
            path_bonds.pop_back();
        };
        // rings through s with s their first atom
        const std::function<void()> walk = [&] {
            for (const auto& [j, b] : neighbours[idx(path.back())]) {
                if (path.size() >= 5 && j == path.front()) close(b);
                if (path.size() >= 6 || j < path.front() || !ring_atom(j) || std::find(path.begin(), path.end(), j) != path.end())
                    continue;
                path.push_back(j);
                path_bonds.push_back(b);
                walk();
                path.pop_back();
                path_bonds.pop_back();
            }
        };
        walk();
    }
    for (std::size_t i = 0; i < n; ++i)
        if (aromatic[i] && atoms[i].Z == 6) free[i] = 0;

    // the shortest bonds first, compared with the length of a double bond
    std::vector<std::pair<double, int>> order;
    for (std::size_t b = 0; b < bonds.size(); ++b) {
        const int za = atoms[idx(bonds[b].a)].Z, zb = atoms[idx(bonds[b].b)].Z;
        if (bonds[b].order == 4 || double_radius(za) == 0 || double_radius(zb) == 0) continue;
        const double single = single_length(za, zb), twofold = double_radius(za) + double_radius(zb);
        const double x = (single - length_of(static_cast<int>(b))) / std::max(single - twofold, 0.05);
        if (x > 0.42) order.emplace_back(-x, static_cast<int>(b));
    }
    std::sort(order.begin(), order.end());
    for (const auto& [unused, b] : order) {
        Bond& bond = bonds[idx(b)];
        int &fa = free[idx(bond.a)], &fb = free[idx(bond.b)];
        if (fa < 1 || fb < 1) continue;
        const int za = atoms[idx(bond.a)].Z, zb = atoms[idx(bond.b)].Z;
        const double twofold = double_radius(za) + double_radius(zb), threefold = triple_radius(za) + triple_radius(zb);
        const bool triple = triple_radius(za) > 0 && triple_radius(zb) > 0 && length_of(b) < 0.5 * (twofold + threefold) &&
                            ((fa >= 2 && fb >= 2) ||
                             // CO, isoelectronic with N₂
                             (za + zb == 14 && neighbours[idx(bond.a)].size() == 1 && neighbours[idx(bond.b)].size() == 1));
        bond.order = triple ? 3 : 2;
        fa -= bond.order - 1;
        fb -= bond.order - 1;
    }
}

double measure_distance(const Vec3& a, const Vec3& b) { return distance(a, b) * kBohrInAngstrom; }

double measure_angle(const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 u = a - b, v = c - b;
    return std::atan2(length(cross(u, v)), dot(u, v)) * 180 / kPi;
}

std::optional<double> measure_dihedral(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) {
    const Vec3 b1 = b - a, b2 = c - b, b3 = d - c;
    const Vec3 n1 = cross(b1, b2), n2 = cross(b2, b3);
    if (length(n1) < 1e-4 * length(b1) * length(b2) || length(n2) < 1e-4 * length(b2) * length(b3) || length(b2) < 1e-9)
        return std::nullopt;
    return std::atan2(length(b2) * dot(b1, n2), dot(n1, n2)) * 180 / kPi;
}

std::vector<Vec3> align(const std::vector<Vec3>& x, const std::vector<Vec3>& y, const std::vector<double>& weights) {
    const std::size_t n = x.size();
    if (n < 2 || y.size() != n) return x;
    double total = 0;
    Vec3 cx, cy;
    const auto w = [&](std::size_t i) { return i < weights.size() ? std::max(weights[i], 0.0) : 1.0; };
    for (std::size_t i = 0; i < n; ++i) {
        total += w(i);
        cx += x[i] * w(i);
        cy += y[i] * w(i);
    }
    if (!(total > 0)) return x;
    cx = cx / total;
    cy = cy / total;
    double S[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    for (std::size_t i = 0; i < n; ++i)
        for (int a = 0; a < 3; ++a)
            for (int b = 0; b < 3; ++b) S[a][b] += w(i) * (x[i][a] - cx[a]) * (y[i][b] - cy[b]);
    // the eigenvector of the largest eigenvalue of Horn's matrix, by Jacobi rotations
    double N[4][4] = {{S[0][0] + S[1][1] + S[2][2], S[1][2] - S[2][1], S[2][0] - S[0][2], S[0][1] - S[1][0]},
                      {0, S[0][0] - S[1][1] - S[2][2], S[0][1] + S[1][0], S[2][0] + S[0][2]},
                      {0, 0, -S[0][0] + S[1][1] - S[2][2], S[1][2] + S[2][1]},
                      {0, 0, 0, -S[0][0] - S[1][1] + S[2][2]}};
    double V[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < i; ++j) N[i][j] = N[j][i];
    for (int sweep = 0; sweep < 60; ++sweep) {
        double off = 0, scale = 0;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) (i == j ? scale : off) += std::fabs(N[i][j]);
        if (!(off > 1e-15 * (scale + off))) break;
        for (int p = 0; p < 3; ++p)
            for (int q = p + 1; q < 4; ++q) {
                if (std::fabs(N[p][q]) < 1e-300) continue;
                const double theta = (N[q][q] - N[p][p]) / (2 * N[p][q]);
                const double t = (theta >= 0 ? 1.0 : -1.0) / (std::fabs(theta) + std::sqrt(theta * theta + 1));
                const double c = 1 / std::sqrt(t * t + 1), s = t * c;
                for (int k = 0; k < 4; ++k) {
                    const double u = N[k][p], v = N[k][q];
                    N[k][p] = c * u - s * v;
                    N[k][q] = s * u + c * v;
                }
                for (int k = 0; k < 4; ++k) {
                    const double u = N[p][k], v = N[q][k];
                    N[p][k] = c * u - s * v;
                    N[q][k] = s * u + c * v;
                }
                for (auto& row : V) {
                    const double u = row[p], v = row[q];
                    row[p] = c * u - s * v;
                    row[q] = s * u + c * v;
                }
            }
    }
    int best = 0;
    for (int k = 1; k < 4; ++k)
        if (N[k][k] > N[best][best]) best = k;
    const Quat q = Quat{V[0][best], V[1][best], V[2][best], V[3][best]}.normalized();
    std::vector<Vec3> out(n);
    for (std::size_t i = 0; i < n; ++i) out[i] = q.rotate(x[i] - cx) + cy;
    return out;
}

void align_sequence(std::vector<Frame>& frames, const std::vector<Atom>& atoms, const std::vector<Vec3>& anchor) {
    std::vector<double> w;
    for (const Atom& a : atoms) w.push_back(std::max(1, a.Z));
    for (std::size_t k = frames.size(); k-- > 0;)
        frames[k].positions = align(frames[k].positions, k + 1 < frames.size() ? frames[k + 1].positions : anchor, w);
}

Orientation principal_axes(const std::vector<Vec3>& p) {
    Orientation o;
    if (p.empty()) return o;
    for (const Vec3& r : p) o.centre += r / static_cast<double>(p.size());
    std::array<std::array<double, 3>, 3> cov{};
    for (const Vec3& r : p)
        for (int a = 0; a < 3; ++a)
            for (int b = 0; b < 3; ++b) cov[idx(a)][idx(b)] += (r[a] - o.centre[a]) * (r[b] - o.centre[b]) / static_cast<double>(p.size());
    const Eigen3 e = symmetric_eigen(cov);
    // every axis with its largest component positive
    const auto positive = [](Vec3 v) {
        int big = 0;
        for (int i = 1; i < 3; ++i)
            if (std::fabs(v[i]) > std::fabs(v[big]) + 1e-9) big = i;
        return v[big] < 0 ? -v : v;
    };
    Vec3 first = positive(e.vectors[0]), second = positive(e.vectors[1]);
    const Vec3 normal = normalized(cross(first, second));
    // Two equal axes (NH₃, benzene): any pair in their plane would do; towards the first atom off the unique axis,
    // so that the planes contain atoms
    if (e.values[0] - e.values[1] < 1e-3 * std::max(e.values[0], 1e-12)) {
        for (const Vec3& r : p) {
            const Vec3 d = r - o.centre, in = d - normal * dot(d, normal);
            if (length(in) > 1e-3) {
                first = normalized(in);
                second = cross(normal, first);
                break;
            }
        }
    }
    o.right = first;
    o.up = second;
    o.toward = normalized(cross(first, second));
    double off = 0;
    for (const Vec3& r : p) off = std::max(off, std::fabs(dot(r - o.centre, o.toward)));
    o.planar = off < 0.05;
    return o;
}

Orientation standard_orientation(const std::vector<Vec3>& p, const std::vector<Atom>& atoms) {
    Orientation o = principal_axes(p);
    if (p.size() < 2) return o;
    std::size_t heavy = 0;
    for (std::size_t i = 1; i < std::min(atoms.size(), p.size()); ++i)
        if (atoms[i].Z > atoms[heavy].Z) heavy = i;
    const Vec3 e1 = o.right, e2 = o.up, e3 = o.toward;
    std::array<double, 3> spread{};
    for (const Vec3& r : p) {
        const Vec3 d = r - o.centre;
        spread[0] += dot(d, e1) * dot(d, e1);
        spread[1] += dot(d, e2) * dot(d, e2);
    }
    const bool degenerate = spread[0] - spread[1] <= 1e-3 * std::max(spread[0], 1e-12);
    if (o.planar && degenerate) {
        // a planar symmetric top (H₃⁺, benzene): the heaviest atom straight above the centre
        const Vec3 d = p[heavy] - o.centre, in = d - e3 * dot(d, e3);
        if (length(in) > 1e-3) {
            o.up = normalized(in);
            o.right = cross(o.up, e3);
        }
    } else if (!o.planar) {
        // a symmetric top (NH₃) with its axis nearly vertical, 25° from above; others 30° off the plane of their
        // two longest axes
        const bool top = spread[1] > 0.8 * spread[0];
        const double a = (top ? 25.0 : 30.0) * kPi / 180;
        o.up = top ? e3 * std::cos(a) + e2 * std::sin(a) : e2 * std::cos(a) + e3 * std::sin(a);
    }
    o.toward = normalized(cross(o.right, o.up));
    // the heaviest atom above the mean of the others: turned upside down with its depth, never mirrored
    double mean = 0;
    for (std::size_t i = 0; i < p.size(); ++i)
        if (i != heavy) mean += dot(p[i] - o.centre, o.up) / static_cast<double>(p.size() - 1);
    if (dot(p[heavy] - o.centre, o.up) < mean - 1e-6) {
        o.up = -o.up;
        o.toward = -o.toward;
    }
    return o;
}

void label_frontier(OrbitalSet& set) {
    if (set.natural) return;
    int homo = -1;
    for (std::size_t k = 0; k < set.orbitals.size(); ++k)
        if (set.orbitals[k].occupation > 0.01) homo = static_cast<int>(k);
    if (homo < 0) return;
    for (std::size_t k = 0; k < set.orbitals.size(); ++k) {
        const int d = static_cast<int>(k) - homo;
        std::string& label = set.orbitals[k].label;
        if (!label.empty()) continue;
        if (d == 0) label = "HOMO";
        else if (d == 1) label = "LUMO";
        else if (d < 0) label = "HOMO\xE2\x88\x92" + std::to_string(-d);
        else label = "LUMO+" + std::to_string(d - 1);
    }
}

}  // namespace psiview
