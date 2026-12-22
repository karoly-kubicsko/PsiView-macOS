#include "psiview/slice.h"

#include <algorithm>
#include <cmath>

namespace psiview {

namespace {

struct Rgb {
    double r, g, b;
};
Rgb mix(const Rgb& a, const Rgb& b, double t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
Rgb of(const Colour& c) { return {c.r, c.g, c.b}; }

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
    s.values = field.Field::sample(g, task);
    for (float v : s.values) s.largest = std::max(s.largest, static_cast<double>(std::fabs(v)));
    return s;
}

Image draw_slice(const Slice& s, const SliceStyle& style) {
    Image im;
    im.width = im.height = s.size;
    const std::size_t n = static_cast<std::size_t>(s.size);
    im.rgba.assign(n * n * 4, 0);
    const Rgb paper = style.dark ? Rgb{0.10, 0.10, 0.12} : Rgb{1, 1, 1}, ink = style.dark ? Rgb{0.92, 0.92, 0.94} : Rgb{0.12, 0.12, 0.16};
    const Rgb positive = of(style.positive), negative = of(style.negative);
    const double level = std::max(style.level, 1e-12);
    const double scale = s.size / 700.0;   // line widths for a picture of 700 points
    parallel_for(n, 16, [&](std::size_t b, std::size_t e) {
        for (std::size_t j = b; j < e; ++j)
            for (std::size_t i = 0; i < n; ++i) {
                const double v = s.values[j * n + i];
                const auto at = [&](std::size_t x, std::size_t y) { return static_cast<double>(s.values[y * n + x]); };
                const std::size_t x0 = i ? i - 1 : 0, x1 = std::min(i + 1, n - 1), y0 = j ? j - 1 : 0, y1 = std::min(j + 1, n - 1);
                const double gx = (at(x1, j) - at(x0, j)) / static_cast<double>(x1 - x0), gy = (at(i, y1) - at(i, y0)) / static_cast<double>(y1 - y0);
                const double slope = std::sqrt(gx * gx + gy * gy) + 1e-30;   // per pixel
                Rgb c = paper;
                if (style.fill) {
                    // half saturated at the level, then slowly to the full colour
                    const double t = std::fabs(v) / level, shade = t / (1 + t);
                    c = mix(paper, v >= 0 ? positive : negative, 0.92 * shade);
                }
                if (style.contours) {
                    // the distance of the pixel from a line f = L is |f - L| / |grad f|
                    const auto line = [&](double value, double width) { return clamp(width / 2 + 0.5 - std::fabs(v - value) / slope, 0, 1); };
                    double cover = 0;
                    for (int k = -2; k <= 5; ++k) {
                        const double l = level * std::pow(2.0, k) * (v >= 0 ? 1 : -1);
                        if (!s.is_signed && v < 0) break;
                        cover = std::max(cover, line(l, (k == 0 ? 2.6 : 1.1) * scale) * (k == 0 ? 0.95 : 0.70));
                    }
                    const Rgb stroke = mix(v >= 0 ? positive : negative, ink, style.fill ? 0.55 : 0.15);
                    c = mix(c, stroke, cover);
                    // the nodal line, where the field does cross zero
                    if (s.is_signed && slope > 1e-5 * level) {
                        const double dash = std::fmod((static_cast<double>(i + j)) / (7 * scale), 2) < 1.1 ? 1 : 0;
                        c = mix(c, ink, 0.6 * dash * line(0, 1.1 * scale));
                    }
                }
                std::uint8_t* px = &im.rgba[4 * (j * n + i)];
                px[0] = static_cast<std::uint8_t>(clamp(c.r, 0, 1) * 255 + 0.5);
                px[1] = static_cast<std::uint8_t>(clamp(c.g, 0, 1) * 255 + 0.5);
                px[2] = static_cast<std::uint8_t>(clamp(c.b, 0, 1) * 255 + 0.5);
                px[3] = static_cast<std::uint8_t>(clamp(style.opacity, 0, 1) * 255 + 0.5);
            }
    });
    return im;
}

Colour potential_colour(double t) {
    t = clamp(t, -1, 1);
    static const Rgb stops[] = {{0.79, 0.09, 0.13}, {0.96, 0.52, 0.30}, {0.97, 0.96, 0.94}, {0.36, 0.63, 0.95}, {0.09, 0.22, 0.80}};
    const double x = (t + 1) * 2;
    const int k = std::min(3, static_cast<int>(x));
    const Rgb c = mix(stops[k], stops[k + 1], x - k);
    return {static_cast<float>(c.r), static_cast<float>(c.g), static_cast<float>(c.b)};
}

}  // namespace psiview
