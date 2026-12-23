#include "psiview/surface.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <unordered_map>

namespace psiview {

namespace {

inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }

// ---- the triangles of the 256 configurations of a cube
//
// Corner c of a cube is (c & 1, c >> 1 & 1, c >> 2 & 1). An edge is its lower corner and its axis:
// number 3 * corner + axis.

struct CubeTable {
    // the edges of the triangles, three per triangle
    std::vector<std::uint8_t> triangles[256];

    // Cuts a loop into triangles along diagonals that do not lie in a face of the cube: the neighbouring cube could have
    // an edge there too, and the two sheets of the surface would hang together. Least number of such diagonals, by
    // dynamic programming over the pieces from i to j.
    static void triangulate(const std::vector<int>& loop, std::vector<std::uint8_t>& out) {
        const auto faces_of = [](int edge) {   // bits 0 ... 5: the faces x = 0, x = 1, y = 0, ... that contain the edge
            const int corner = edge / 3, axis = edge % 3;
            int bits = 0;
            for (int a = 0; a < 3; ++a)
                if (a != axis) bits |= 1 << (2 * a + (corner >> a & 1));
            return bits;
        };
        const int n = static_cast<int>(loop.size());
        const auto bad = [&](int i, int j) {
            if (j - i < 2 || (i == 0 && j == n - 1)) return 0;   // a side of the loop
            return (faces_of(loop[idx(i)]) & faces_of(loop[idx(j)])) != 0 ? 1 : 0;
        };
        std::vector<std::vector<int>> cost(idx(n), std::vector<int>(idx(n), 0)), split = cost;
        for (int l = 2; l < n; ++l)
            for (int i = 0; i + l < n; ++i) {
                int& best = cost[idx(i)][idx(i + l)];
                best = 1000;
                for (int k = i + 1; k < i + l; ++k) {
                    const int c = cost[idx(i)][idx(k)] + cost[idx(k)][idx(i + l)] + bad(i, k) + bad(k, i + l);
                    if (c < best) {
                        best = c;
                        split[idx(i)][idx(i + l)] = k;
                    }
                }
            }
        std::vector<std::pair<int, int>> open{{0, n - 1}};
        while (!open.empty()) {
            const auto [i, j] = open.back();
            open.pop_back();
            if (j - i < 2) continue;
            const int k = split[idx(i)][idx(j)];
            for (int v : {i, j, k}) out.push_back(static_cast<std::uint8_t>(loop[idx(v)]));
            open.emplace_back(i, k);
            open.emplace_back(k, j);
        }
    }

    CubeTable() {
        // the corners of the faces, counter-clockwise seen from outside
        static const int faces[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
        const auto edge = [](int a, int b) {
            const int low = std::min(a, b), axis = (a ^ b) == 1 ? 0 : ((a ^ b) == 2 ? 1 : 2);
            return 3 * low + axis;
        };
        for (int config = 0; config < 256; ++config) {
            const auto inside = [&](int c) { return (config >> c & 1) != 0; };
            // On every face each run of inside corners is cut off by one segment, from the edge where the
            // walk around the face enters the run to the edge where it leaves. The two faces at an edge see
            // it in opposite directions, so the segments join head to tail into closed loops.
            int next[24];
            std::fill(next, next + 24, -1);
            for (const auto& f : faces)
                for (int s = 0; s < 4; ++s) {
                    if (inside(f[s]) || !inside(f[(s + 1) % 4])) continue;
                    int e = s + 1;
                    while (inside(f[(e + 1) % 4])) ++e;
                    next[edge(f[e % 4], f[(e + 1) % 4])] = edge(f[s], f[(s + 1) % 4]);
                }
            for (int start = 0; start < 24; ++start) {
                if (next[start] < 0) continue;
                std::vector<int> loop;
                for (int e = start; next[e] >= 0;) {
                    loop.push_back(e);
                    const int n = next[e];
                    next[e] = -1;
                    e = n;
                }
                triangulate(loop, triangles[config]);
            }
        }
    }
};

const CubeTable& cube_table() {
    static const CubeTable t;
    return t;
}

Vec3 vertex(const std::vector<float>& v, std::size_t i) { return {v[3 * i], v[3 * i + 1], v[3 * i + 2]}; }

void store(std::vector<float>& v, std::size_t i, const Vec3& p) {
    v[3 * i] = static_cast<float>(p.x);
    v[3 * i + 1] = static_cast<float>(p.y);
    v[3 * i + 2] = static_cast<float>(p.z);
}

// Normals as the area-weighted sums over the triangles.
void normals_from_triangles(Mesh& m) {
    std::vector<Vec3> n(m.vertex_count());
    for (std::size_t t = 0; t < m.triangles.size(); t += 3) {
        const std::size_t a = m.triangles[t], b = m.triangles[t + 1], c = m.triangles[t + 2];
        const Vec3 f = cross(vertex(m.positions, b) - vertex(m.positions, a), vertex(m.positions, c) - vertex(m.positions, a));
        n[a] += f;
        n[b] += f;
        n[c] += f;
    }
    m.normals.resize(m.positions.size());
    for (std::size_t i = 0; i < n.size(); ++i) store(m.normals, i, normalized(n[i]));
}

// Moves the vertices along the gradient onto sign * f = level (Newton's method, at most half a grid step)
// and takes the normals from the gradient there.
void refine(Mesh& m, const Field& field, double level, double sign, double step, bool move, const Task* task) {
    parallel_for(m.vertex_count(), 512, [&](std::size_t b, std::size_t e) {
        check(task);
        for (std::size_t i = b; i < e; ++i) {
            const Vec3 start = vertex(m.positions, i);
            Vec3 p = start, g;
            double f = sign * field.value(p, g) - level;
            if (move) {
                double best = std::fabs(f);
                Vec3 q = p;
                for (int round = 0; round < 4 && best > 1e-6 * level; ++round) {
                    const double g2 = length2(g);
                    if (!(g2 > 1e-24)) break;
                    Vec3 d = g * (-sign * f / g2);
                    const double n = length(d);
                    if (n > 0.5 * step) d *= 0.5 * step / n;
                    q = p + d;
                    if (distance(q, start) > 0.75 * step) break;
                    Vec3 h;
                    const double v = sign * field.value(q, h) - level;
                    if (!(std::fabs(v) < best)) break;
                    best = std::fabs(v);
                    p = q;
                    f = v;
                    g = h;
                }
                store(m.positions, i, p);
            }
            if (length2(g) > 1e-24) store(m.normals, i, normalized(g * -sign));
        }
    });
}

}  // namespace

Mesh marching_cubes(const std::vector<float>& f, const Grid& g, double level, double sign, const Task* task) {
    Mesh m;
    const int nx = g.n[0], ny = g.n[1], nz = g.n[2];
    if (nx < 2 || ny < 2 || nz < 2 || f.size() != g.size()) return m;
    const CubeTable& table = cube_table();
    const float c = static_cast<float>(level), s = sign < 0 ? -1.0f : 1.0f;
    const std::size_t layer = idx(nx) * idx(ny);
    // vertices on the edges that start in the lower and in the upper layer, by axis
    std::vector<std::uint32_t> ids[2][3];
    constexpr std::uint32_t none = 0xFFFFFFFFu;
    for (auto& level_ids : ids)
        for (auto& a : level_ids) a.assign(layer, none);
    std::vector<std::uint8_t> in(layer * 2);
    const auto classify = [&](int k, std::size_t at) {
        const float* v = &f[idx(k) * layer];
        for (std::size_t i = 0; i < layer; ++i) in[at + i] = s * v[i] >= c ? 1 : 0;
    };
    classify(0, 0);
    // a mirrored set of axes would turn the triangles inside out
    const bool mirrored = dot(g.axes[0], cross(g.axes[1], g.axes[2])) < 0;
    for (int k = 0; k + 1 < nz; ++k) {
        check(task);
        const std::size_t low = (k % 2) ? layer : 0, high = layer - low;
        classify(k + 1, high);
        auto &below = ids[k % 2], &above = ids[1 - k % 2];
        for (auto& a : above) std::fill(a.begin(), a.end(), none);
        std::fill(below[2].begin(), below[2].end(), none);
        for (int j = 0; j + 1 < ny; ++j)
            for (int i = 0; i + 1 < nx; ++i) {
                const std::size_t o = idx(j) * idx(nx) + idx(i);
                const std::uint8_t *a = &in[low + o], *b = &in[high + o];
                const int config = a[0] | a[1] << 1 | a[nx] << 2 | a[nx + 1] << 3 | b[0] << 4 | b[1] << 5 | b[nx] << 6 |
                                   b[nx + 1] << 7;
                if (config == 0 || config == 255) continue;
                const auto& tri = table.triangles[config];
                std::uint32_t v[3] = {0, 0, 0};
                for (std::size_t t = 0; t < tri.size(); ++t) {
                    const int corner = tri[t] / 3, axis = tri[t] % 3;
                    const int ci = i + (corner & 1), cj = j + (corner >> 1 & 1), ck = corner >> 2 & 1;
                    std::uint32_t& id = (ck ? above : below)[idx(axis)][idx(cj) * idx(nx) + idx(ci)];
                    if (id == none) {
                        id = static_cast<std::uint32_t>(m.vertex_count());
                        const float f0 = s * f[g.index(ci, cj, k + ck)];
                        const float f1 = s * f[g.index(ci + (axis == 0), cj + (axis == 1), k + ck + (axis == 2))];
                        const double w = clamp(static_cast<double>((c - f0) / (f1 - f0)), 1e-3, 1 - 1e-3);
                        const Vec3 p = g.point(ci + (axis == 0 ? w : 0), cj + (axis == 1 ? w : 0), k + ck + (axis == 2 ? w : 0));
                        m.positions.push_back(static_cast<float>(p.x));
                        m.positions.push_back(static_cast<float>(p.y));
                        m.positions.push_back(static_cast<float>(p.z));
                    }
                    v[t % 3] = id;
                    if (t % 3 == 2) {
                        m.triangles.push_back(v[0]);
                        m.triangles.push_back(mirrored ? v[2] : v[1]);
                        m.triangles.push_back(mirrored ? v[1] : v[2]);
                    }
                }
            }
    }
    normals_from_triangles(m);
    return m;
}

// ------------------------------------------------------------------------------------- survey

Survey::Survey(const Field& field, const Task* task) {
    if (field.slow) return;   // minutes for a potential, and nobody asks for its isosurfaces
    Box box = field.extent(field.measure == Field::Measure::square ? 3e-4 : 1e-6);
    if (box.empty()) {
        box.add({-1, -1, -1});
        box.add({1, 1, 1});
    }
    const Vec3 size = box.size();
    double step = 0.4;
    const double volume = std::max(size.x, 1.0) * std::max(size.y, 1.0) * std::max(size.z, 1.0);
    // small boxes (core orbitals of heavy atoms) finer, large ones coarser
    step = clamp(std::cbrt(volume / 250000.0), 0.02, 0.4);
    if (volume / (step * step * step) > 1.5e6) step = std::cbrt(volume / 1.5e6);
    grid_ = Grid::over(box, step);
    values_ = field.sample(grid_, task);
    const std::size_t n = values_.size();
    sorted_.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const float a = std::fabs(values_[i]);
        sorted_[i] = std::isfinite(a) ? a : 0.0f;
    }
    std::sort(sorted_.begin(), sorted_.end());
    largest_ = n ? sorted_.back() : 0;
    cumulative_.resize(n);
    double sum = 0;
    const double cell = grid_.cell();
    for (std::size_t i = 0; i < n; ++i) {
        const double a = sorted_[i];
        sum += (field.measure == Field::Measure::square ? a * a : a) * cell;
        cumulative_[i] = sum;
    }
    total_ = field.integral > 0 ? field.integral : sum;
}

double Survey::enclosed(double level) const {
    if (!(total_ > 0) || sorted_.empty()) return kNone;
    if (level > largest_) return 0;
    // The part outside the surface is smooth and well sampled; the inside may have a cusp at a nucleus, so
    // it is what the outside leaves of the known integral.
    const auto it = std::lower_bound(sorted_.begin(), sorted_.end(), static_cast<float>(level));
    const std::size_t k = static_cast<std::size_t>(it - sorted_.begin());
    const double outside = k == 0 ? 0 : cumulative_[k - 1];
    return clamp(1 - outside / total_, 0, 1);
}

double Survey::level_for(double share) const {
    if (!(total_ > 0) || sorted_.empty()) return kNone;
    const double outside = clamp(1 - share, 0, 1) * total_;
    const auto it = std::lower_bound(cumulative_.begin(), cumulative_.end(), outside);
    const std::size_t k = std::min(static_cast<std::size_t>(it - cumulative_.begin()), sorted_.size() - 1);
    return sorted_[k];
}

Box Survey::region(double level) const {
    Box box;
    const float c = static_cast<float>(level);
    for (int k = 0; k < grid_.n[2]; ++k)
        for (int j = 0; j < grid_.n[1]; ++j) {
            const float* row = &values_[grid_.index(0, j, k)];
            int a = 0, b = grid_.n[0] - 1;
            while (a <= b && !(std::fabs(row[a]) >= c)) ++a;
            if (a > b) continue;
            while (!(std::fabs(row[b]) >= c)) --b;
            box.add(grid_.point(a, j, k));
            box.add(grid_.point(b, j, k));
        }
    return box;
}

// ------------------------------------------------------------------------------------- surfaces

Surface compute_surface(const Field& field, const Survey& survey, const SurfaceOptions& options, const Task* task) {
    Surface out;
    out.level = options.level;
    if (!(options.level > 0)) return out;
    const auto* volume = dynamic_cast<const VolumeField*>(&field);
    if (volume) {
        // A volume is drawn on its own grid; a coarse one on a grid twice as fine (cubic interpolation).
        const Volume& v = volume->volume();
        Grid g = v.grid;
        const bool finer = v.grid.spacing() > 0.21 && v.grid.size() * 8 <= 12000000;
        std::vector<float> fine;
        if (finer) {
            for (std::size_t k = 0; k < 3; ++k) {
                g.axes[k] = v.grid.axes[k] * 0.5;
                g.n[k] = 2 * v.grid.n[k] - 1;
            }
            fine = field.Field::sample(g, task);
        }
        const std::vector<float>& f = finer ? fine : v.values;
        out.spacing = g.spacing();
        out.positive = marching_cubes(f, g, options.level, 1, task);
        if (field.is_signed) out.negative = marching_cubes(f, g, options.level, -1, task);
        refine(out.positive, field, options.level, 1, g.spacing(), options.refine && finer, task);
        refine(out.negative, field, options.level, -1, g.spacing(), options.refine && finer, task);
        for (int k = 0; k < g.n[2] && !out.cut; ++k)
            for (int j = 0; j < g.n[1] && !out.cut; ++j)
                for (int i = 0; i < g.n[0]; ++i) {
                    if (i > 0 && i < g.n[0] - 1 && j > 0 && j < g.n[1] - 1 && k > 0 && k < g.n[2] - 1) {
                        i = g.n[0] - 2;
                        continue;
                    }
                    const float a = f[g.index(i, j, k)];
                    if ((field.is_signed ? std::fabs(a) : a) >= options.level) {
                        out.cut = true;
                        break;
                    }
                }
        return out;
    }
    // Half the level, so that a lobe between the coarse points is not missed
    Box box = survey.region(0.5 * options.level);
    if (box.empty()) {
        if (survey.largest() < 0.2 * options.level) return out;
        box = field.extent(options.level);
    }
    box.grow(1.5 * survey.spacing());
    const Vec3 size = box.size();
    double step = std::cbrt(size.x * size.y * size.z / std::max(options.max_points, 1000));
    Grid g = Grid::over(box, step);
    while (g.size() > static_cast<std::size_t>(std::max(options.max_points, 1000))) g = Grid::over(box, step *= 1.01);
    // at least two cells between a surface and the end of the grid
    out.spacing = step;
    const std::vector<float> f = field.sample(g, task);
    out.positive = marching_cubes(f, g, options.level, 1, task);
    if (field.is_signed) out.negative = marching_cubes(f, g, options.level, -1, task);
    refine(out.positive, field, options.level, 1, step, options.refine, task);
    refine(out.negative, field, options.level, -1, step, options.refine, task);
    return out;
}

namespace {

constexpr int kTerms = 14;

// Solves the symmetric system A x = b (Cholesky); the solution takes the place of b.
bool solve(double A[kTerms][kTerms], double b[kTerms]) {
    constexpr int n = kTerms;
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j <= i; ++j) {
            double s = A[i][j];
            for (int k = 0; k < j; ++k) s -= A[i][k] * A[j][k];
            if (i != j) {
                A[i][j] = s / A[j][j];
            } else {
                if (!(s > 0)) return false;
                A[i][i] = std::sqrt(s);
            }
        }
        double s = b[i];
        for (int k = 0; k < i; ++k) s -= A[i][k] * b[k];
        b[i] = s / A[i][i];
    }
    for (int i = n - 1; i >= 0; --i) {
        for (int k = i + 1; k < n; ++k) b[i] -= A[k][i] * b[k];
        b[i] /= A[i][i];
    }
    return std::isfinite(b[0]);
}

// The values of a smooth field at all vertices from those at a few of them, about `h` apart: around every vertex a
// polynomial (cubic in the plane of the surface, quadratic across it) is fitted to the nearest known values (moving least
// squares). Where it does not go through them, as in deep creases, the value is computed. `exact` keeps what is computed
// (NaN: not yet). False if there is little to gain, or if a sample of vertices misses the exact values: by more than half
// the tolerance on the average, or one of them by 2.5 times as much.
bool paint_from_few(Mesh& mesh, const Field& paint, double h, double tolerance, std::vector<float>& exact, const Task* task) {
    const std::size_t n = mesh.vertex_count();
    Box box;
    for (std::size_t i = 0; i < n; ++i) box.add(vertex(mesh.positions, i));
    const Vec3 size = box.size();
    const std::array<std::int64_t, 3> cells{static_cast<std::int64_t>(size.x / h) + 1, static_cast<std::int64_t>(size.y / h) + 1, static_cast<std::int64_t>(size.z / h) + 1};
    const auto cell = [&](const Vec3& p) {
        return std::array<std::int64_t, 3>{std::min(cells[0] - 1, static_cast<std::int64_t>((p.x - box.lo.x) / h)), std::min(cells[1] - 1, static_cast<std::int64_t>((p.y - box.lo.y) / h)),
                                           std::min(cells[2] - 1, static_cast<std::int64_t>((p.z - box.lo.z) / h))};
    };
    const auto key = [&](std::int64_t x, std::int64_t y, std::int64_t z) { return (x * cells[1] + y) * cells[2] + z; };
    // the vertex nearest to the middle of every cell the surface passes
    std::unordered_map<std::int64_t, std::pair<std::uint32_t, double>> known;
    for (std::size_t i = 0; i < n; ++i) {
        const Vec3 p = vertex(mesh.positions, i);
        const auto c = cell(p);
        const Vec3 middle = box.lo + Vec3{static_cast<double>(c[0]) + 0.5, static_cast<double>(c[1]) + 0.5, static_cast<double>(c[2]) + 0.5} * h;
        const double d = length2(p - middle);
        const auto [it, fresh] = known.try_emplace(key(c[0], c[1], c[2]), static_cast<std::uint32_t>(i), d);
        if (!fresh && d < it->second.second) it->second = {static_cast<std::uint32_t>(i), d};
    }
    if (known.size() * 3 > n) return false;
    std::vector<std::uint32_t> few;
    for (const auto& [k, v] : known) few.push_back(v.first);
    std::sort(few.begin(), few.end());
    const auto compute = [&](std::size_t i) {
        if (std::isnan(exact[i])) exact[i] = static_cast<float>(paint.quick(vertex(mesh.positions, i)));
        return exact[i];
    };
    parallel_for(few.size(), 32, [&](std::size_t b, std::size_t e) {
        check(task);
        for (std::size_t i = b; i < e; ++i) compute(few[i]);
    });
    const double reach = 2.4;   // of the fit, in units of h
    parallel_for(n, 512, [&](std::size_t b, std::size_t e) {
        check(task);
        for (std::size_t i = b; i < e; ++i) {
            if (!std::isnan(exact[i])) {
                mesh.values[i] = exact[i];
                continue;
            }
            const Vec3 p = vertex(mesh.positions, i), w = normalized(vertex(mesh.normals, i));
            const Vec3 u = normalized(cross(std::fabs(w.x) < 0.8 ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, w)), v = cross(w, u);
            const auto c = cell(p);
            double A[kTerms][kTerms] = {}, x[kTerms] = {};
            double rows[125][kTerms], weights[125], values[125];
            int count = 0;
            for (std::int64_t cx = std::max<std::int64_t>(0, c[0] - 2); cx <= std::min(cells[0] - 1, c[0] + 2); ++cx)
                for (std::int64_t cy = std::max<std::int64_t>(0, c[1] - 2); cy <= std::min(cells[1] - 1, c[1] + 2); ++cy)
                    for (std::int64_t cz = std::max<std::int64_t>(0, c[2] - 2); cz <= std::min(cells[2] - 1, c[2] + 2); ++cz) {
                        const auto it = known.find(key(cx, cy, cz));
                        if (it == known.end()) continue;
                        const std::size_t k = it->second.first;
                        const Vec3 d = (vertex(mesh.positions, k) - p) / h;
                        const double r = length(d);
                        if (r >= reach || dot(vertex(mesh.normals, k), w) < 0.2) continue;   // not from another side of the surface
                        const double weight = std::exp(-0.9 * r * r) * (1 - r / reach);
                        const double q = dot(d, u), s = dot(d, v), t = dot(d, w);
                        const double terms[kTerms] = {1, q, s, t, q * q, q * s, s * s, q * t, s * t, t * t, q * q * q, q * q * s, q * s * s, s * s * s};
                        for (int a = 0; a < kTerms; ++a) {
                            rows[count][a] = terms[a];
                            for (int g = 0; g <= a; ++g) A[a][g] += weight * terms[a] * terms[g];
                            x[a] += weight * terms[a] * static_cast<double>(exact[k]);
                        }
                        weights[count] = weight;
                        values[count] = static_cast<double>(exact[k]);
                        ++count;
                    }
            // flat pieces say nothing about the direction across the surface: a small penalty keeps the system regular
            const double whole = A[0][0];
            for (int a = 1; a < kTerms; ++a) A[a][a] += 1e-7 * whole;
            bool smooth = count >= kTerms + 3 && solve(A, x);
            if (smooth) {
                double miss = 0;
                for (int k = 0; k < count; ++k) {
                    double e = -values[k];
                    for (int a = 0; a < kTerms; ++a) e += rows[k][a] * x[a];
                    miss += weights[k] * e * e;
                }
                smooth = miss < 0.04 * tolerance * tolerance * whole;
            }
            mesh.values[i] = smooth ? static_cast<float>(x[0]) : compute(i);
        }
    });
    // is it good enough?
    constexpr std::size_t kSample = 240;
    std::array<double, kSample> miss{};
    parallel_for(kSample, 8, [&](std::size_t b, std::size_t e) {
        check(task);
        for (std::size_t k = b; k < e; ++k) {
            const std::size_t i = k * n / kSample;
            miss[k] = static_cast<double>(mesh.values[i]) - static_cast<double>(compute(i));
        }
    });
    double worst = 0, sum = 0;
    for (double m : miss) {
        worst = std::max(worst, std::fabs(m));
        sum += m * m;
    }
    return worst < 2.5 * tolerance && std::sqrt(sum / kSample) < 0.5 * tolerance;
}

}  // namespace

void paint_mesh(Mesh& mesh, const Field& paint, const Task* task, double tolerance) {
    const std::size_t n = mesh.vertex_count();
    mesh.values.assign(n, 0.0f);
    std::vector<float> exact;
    if (paint.slow && tolerance > 0 && n > 2000) {
        exact.assign(n, std::numeric_limits<float>::quiet_NaN());
        for (const double h : {0.8, 0.5})
            if (paint_from_few(mesh, paint, h, tolerance, exact, task)) return;
    }
    parallel_for(n, 128, [&](std::size_t b, std::size_t e) {
        check(task);
        for (std::size_t i = b; i < e; ++i) mesh.values[i] = !exact.empty() && !std::isnan(exact[i]) ? exact[i] : static_cast<float>(tolerance > 0 ? paint.quick(vertex(mesh.positions, i)) : paint.value(vertex(mesh.positions, i)));
    });
}

double mesh_volume(const Mesh& m) {
    double v = 0;
    for (std::size_t t = 0; t < m.triangles.size(); t += 3)
        v += dot(vertex(m.positions, m.triangles[t]),
                 cross(vertex(m.positions, m.triangles[t + 1]), vertex(m.positions, m.triangles[t + 2])));
    return v / 6;
}

double mesh_area(const Mesh& m) {
    double a = 0;
    for (std::size_t t = 0; t < m.triangles.size(); t += 3) {
        const Vec3 p = vertex(m.positions, m.triangles[t]);
        a += length(cross(vertex(m.positions, m.triangles[t + 1]) - p, vertex(m.positions, m.triangles[t + 2]) - p));
    }
    return a / 2;
}

}  // namespace psiview
