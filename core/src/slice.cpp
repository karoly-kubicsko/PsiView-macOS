#include "psiview/slice.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <tuple>

namespace psiview {

namespace {

struct Rgb {
    double r, g, b;
};
Rgb mix(const Rgb& a, const Rgb& b, double t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
Rgb of(const Colour& c) { return {c.r, c.g, c.b}; }
Colour to_colour(const Rgb& c) { return {static_cast<float>(clamp(c.r, 0, 1)), static_cast<float>(clamp(c.g, 0, 1)), static_cast<float>(clamp(c.b, 0, 1))}; }

Rgb paper_of(const SliceStyle& s) { return s.dark ? Rgb{0.10, 0.10, 0.12} : Rgb{1, 1, 1}; }
Rgb ink_of(const SliceStyle& s) { return s.dark ? Rgb{0.92, 0.92, 0.94} : Rgb{0.12, 0.12, 0.16}; }

// The colour where the function has the value v; `solid`: how opaque. A clear plate where the field is weak, so that it does
// not hide what is behind it; half saturated at the level, then slowly to the full colour.
Rgb fill_of(double v, const SliceStyle& s, double& solid) {
    solid = 0.32;
    if (!s.fill) return paper_of(s);
    const double t = std::fabs(v) / std::max(s.level, 1e-12), shade = t / (1 + t);
    solid += 0.68 * smoothstep(shade / 0.4);
    return mix(paper_of(s), of(v >= 0 ? s.positive : s.negative), 0.92 * shade);
}
Rgb line_of(double v, const SliceStyle& s) { return mix(of(v >= 0 ? s.positive : s.negative), ink_of(s), s.fill ? 0.55 : 0.15); }

// The value between f1 and f2 of the cubic through four equidistant values
double cubic(double f0, double f1, double f2, double f3, double t) {
    const double a = t + 1, b = t, c = t - 1, d = t - 2;
    return -b * c * d / 6 * f0 + a * c * d / 2 * f1 - a * b * d / 2 * f2 + a * b * c / 6 * f3;
}

// The values of a slow, smooth field on `size` x `size` points: computed on a coarse lattice, and between its points only
// where a cubic through them is not good enough (near the nuclei); then a cubic enlargement.
std::vector<float> sample_smooth(const Field& field, const SlicePlane& plane, int size, const Task* task) {
    constexpr int kCells = 256, kNodes = kCells + 1, kCoarse = 4;
    const Vec3 corner = plane.centre - plane.right * plane.half_width + plane.up * plane.half_width;
    const double step = 2 * plane.half_width / kCells;
    std::vector<double> f(static_cast<std::size_t>(kNodes) * kNodes, 0.0);
    const auto at = [&](int x, int y) -> double& { return f[static_cast<std::size_t>(y) * kNodes + static_cast<std::size_t>(x)]; };
    std::vector<std::pair<int, int>> wanted;
    const auto compute = [&] {
        parallel_for(wanted.size(), 32, [&](std::size_t b, std::size_t e) {
            check(task);
            for (std::size_t k = b; k < e; ++k) {
                const auto [x, y] = wanted[k];
                at(x, y) = field.quick(corner + plane.right * (step * x) - plane.up * (step * y));
            }
        });
        wanted.clear();
    };
    for (int y = 0; y < kNodes; y += kCoarse)
        for (int x = 0; x < kNodes; x += kCoarse) wanted.emplace_back(x, y);
    compute();
    // the middle of a stretch of the coarser lattice, along x or y; true if the cubic and the straight line agree well
    const auto middle = [&](int x, int y, int dx, int dy, int s, double& value) {
        const double b = at(x - dx * s, y - dy * s), c = at(x + dx * s, y + dy * s);
        const int back = dx ? x - 3 * s : y - 3 * s, ahead = dx ? x + 3 * s : y + 3 * s;
        const double a = back >= 0 ? at(x - 3 * dx * s, y - 3 * dy * s) : 2 * b - c, d = ahead < kNodes ? at(x + 3 * dx * s, y + 3 * dy * s) : 2 * c - b;
        value = cubic(a, b, c, d, 0.5);
        return std::fabs(value - 0.5 * (b + c)) < 0.04 * std::max(0.01, std::fabs(value));
    };
    // where the test fails, everything around is computed as well: a nucleus between the points of the coarse lattice shows
    // in the values next to it only
    std::vector<char> rough(f.size(), 0);
    const auto mark = [&](int x, int y) -> char& { return rough[static_cast<std::size_t>(y) * kNodes + static_cast<std::size_t>(x)]; };
    for (int s = kCoarse / 2; s >= 1; s /= 2)
        // between neighbours in a row or a column first, then in the middle of four
        for (const bool centres : {false, true}) {
            const auto each = [&](const std::function<void(int, int, bool, bool)>& body) {
                for (int y = 0; y < kNodes; y += s)
                    for (int x = 0; x < kNodes; x += s) {
                        const bool ox = (x / s) % 2, oy = (y / s) % 2;
                        if ((ox || oy) && (ox && oy) == centres) body(x, y, ox, oy);
                    }
            };
            each([&](int x, int y, bool ox, bool oy) {
                double sum = 0;
                bool good = true;
                for (const auto& [on, dx, dy] : {std::tuple{ox, 1, 0}, std::tuple{oy, 0, 1}}) {
                    if (!on) continue;
                    double v = 0;
                    good = middle(x, y, dx, dy, s, v) && good;
                    sum += centres ? 0.5 * v : v;
                }
                at(x, y) = sum;
                if (good) return;
                mark(x, y) = 1;
                for (int k : {-s, s}) {
                    if (ox) mark(x + k, y) = 1;
                    if (oy) mark(x, y + k) = 1;
                }
            });
            each([&](int x, int y, bool ox, bool oy) {
                if (mark(x, y) || (ox && (mark(x - s, y) || mark(x + s, y))) || (oy && (mark(x, y - s) || mark(x, y + s)))) wanted.emplace_back(x, y);
            });
            compute();
        }
    std::vector<float> values(static_cast<std::size_t>(size) * static_cast<std::size_t>(size));
    const auto node = [&](int x, int y) { return at(std::max(0, std::min(x, kCells)), std::max(0, std::min(y, kCells))); };
    parallel_for(static_cast<std::size_t>(size), 16, [&](std::size_t b, std::size_t e) {
        for (std::size_t j = b; j < e; ++j)
            for (int i = 0; i < size; ++i) {
                const double px = static_cast<double>(i) * kCells / (size - 1), py = static_cast<double>(j) * kCells / (size - 1);
                const int x = std::min(static_cast<int>(px), kCells - 1), y = std::min(static_cast<int>(py), kCells - 1);
                double row[4];
                for (int k = 0; k < 4; ++k) row[k] = cubic(node(x - 1, y - 1 + k), node(x, y - 1 + k), node(x + 1, y - 1 + k), node(x + 2, y - 1 + k), px - x);
                values[j * static_cast<std::size_t>(size) + static_cast<std::size_t>(i)] = static_cast<float>(cubic(row[0], row[1], row[2], row[3], py - y));
            }
    });
    return values;
}

}  // namespace

Slice compute_slice(const Field& field, const SlicePlane& plane, int size, const Task* task) {
    Slice s;
    s.plane = plane;
    s.size = std::max(2, std::min(size, 4096));
    s.is_signed = field.is_signed;
    const double step = 2 * plane.half_width / (s.size - 1);
    Grid g;
    g.origin = plane.centre - plane.right * plane.half_width + plane.up * plane.half_width;
    g.axes = {plane.right * step, plane.up * -step, cross(plane.right, plane.up)};
    g.n = {s.size, s.size, 1};
    s.values = field.slow && s.size > 100 ? sample_smooth(field, plane, s.size, task) : field.Field::sample(g, task);
    for (float v : s.values) s.largest = std::max(s.largest, static_cast<double>(std::fabs(v)));
    return s;
}

Image draw_slice(const Slice& s, const SliceStyle& style) {
    Image im;
    im.width = im.height = s.size;
    const std::size_t n = static_cast<std::size_t>(s.size);
    im.rgba.assign(n * n * 4, 0);
    const Rgb ink = ink_of(style);
    const double level = std::max(style.level, 1e-12);
    const double scale = s.size / 700.0;   // line widths for a picture of 700 points
    const double frame = std::max(1.0, 2.2 * scale);
    parallel_for(n, 16, [&](std::size_t b, std::size_t e) {
        for (std::size_t j = b; j < e; ++j)
            for (std::size_t i = 0; i < n; ++i) {
                const double v = s.values[j * n + i];
                const auto at = [&](std::size_t x, std::size_t y) { return static_cast<double>(s.values[y * n + x]); };
                const std::size_t x0 = i ? i - 1 : 0, x1 = std::min(i + 1, n - 1), y0 = j ? j - 1 : 0, y1 = std::min(j + 1, n - 1);
                const double gx = (at(x1, j) - at(x0, j)) / static_cast<double>(x1 - x0), gy = (at(i, y1) - at(i, y0)) / static_cast<double>(y1 - y0);
                const double slope = std::sqrt(gx * gx + gy * gy) + 1e-30;   // per pixel
                double solid;
                Rgb c = fill_of(v, style, solid);
                if (style.contours) {
                    // the distance of the pixel from a line f = L is |f - L| / |grad f|
                    const auto line = [&](double value, double width) { return clamp(width / 2 + 0.5 - std::fabs(v - value) / slope, 0, 1); };
                    double cover = 0;
                    for (int k = -2; k <= 5; ++k) {
                        const double l = level * std::pow(2.0, k) * (v >= 0 ? 1 : -1);
                        if (!s.is_signed && v < 0) break;
                        cover = std::max(cover, line(l, (k == 0 ? 2.6 : 1.1) * scale) * (k == 0 ? 0.95 : 0.70));
                    }
                    c = mix(c, line_of(v, style), cover);
                    solid = std::max(solid, cover);
                    // the nodal line, where the field does cross zero
                    if (s.is_signed && slope > 1e-5 * level) {
                        const double dash = std::fmod((static_cast<double>(i + j)) / (7 * scale), 2) < 1.1 ? 1 : 0, nodal = dash * line(0, 1.1 * scale);
                        c = mix(c, ink, 0.6 * nodal);
                        solid = std::max(solid, 0.8 * nodal);
                    }
                }
                if (static_cast<double>(std::min({i, j, n - 1 - i, n - 1 - j})) < frame) {
                    c = mix(c, ink, 0.45);
                    solid = std::max(solid, 0.75);
                }
                std::uint8_t* px = &im.rgba[4 * (j * n + i)];
                px[0] = static_cast<std::uint8_t>(clamp(c.r, 0, 1) * 255 + 0.5);
                px[1] = static_cast<std::uint8_t>(clamp(c.g, 0, 1) * 255 + 0.5);
                px[2] = static_cast<std::uint8_t>(clamp(c.b, 0, 1) * 255 + 0.5);
                px[3] = static_cast<std::uint8_t>(clamp(style.opacity * solid, 0, 1) * 255 + 0.5);
            }
    });
    return im;
}

Colour slice_fill(double v, const SliceStyle& style, double& opacity) {
    double solid;
    const Colour c = to_colour(fill_of(v, style, solid));
    opacity = clamp(style.opacity * solid, 0, 1);
    return c;
}
Colour slice_line(double v, const SliceStyle& style) { return to_colour(line_of(v, style)); }
Colour slice_ink(const SliceStyle& style) { return to_colour(ink_of(style)); }

Colour potential_colour(double t) {
    t = clamp(t, -1, 1);
    static const Rgb stops[] = {{0.79, 0.09, 0.13}, {0.96, 0.52, 0.30}, {0.97, 0.96, 0.94}, {0.36, 0.63, 0.95}, {0.09, 0.22, 0.80}};
    const double x = (t + 1) * 2;
    const int k = std::min(3, static_cast<int>(x));
    const Rgb c = mix(stops[k], stops[k + 1], x - k);
    return {static_cast<float>(c.r), static_cast<float>(c.g), static_cast<float>(c.b)};
}

std::string slice_note(const Slice& slice, double level) {
    if (slice.largest >= 0.25 * level) return "";   // the lowest line of draw_slice
    if (slice.is_signed && slice.largest < 0.01 * level) return "This is a nodal plane: the function is zero in it. Move the plane or choose another one.";
    return "The values in this plane are below the lowest contour line. Move the plane or lower the isovalue.";
}

}  // namespace psiview
