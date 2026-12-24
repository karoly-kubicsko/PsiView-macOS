#include "psiview/ray.h"

#include <algorithm>
#include <cmath>

#include "psiview/elements.h"
#include "psiview/trace.h"

namespace psiview {

namespace {

constexpr double kSunWidth = 0.09;    // half the width of the main light as an angle: the edges of shadows are soft
constexpr double kSunLeft = 0.30;     // what of it reaches the middle of a shadow
constexpr double kOcclusion = 0.85;   // how dark a place without any open surroundings is

double part_of_one(double x) { return x - std::floor(x); }

// Points spread evenly over a square (M. Roberts' sequence R2)
void spread(int k, double shift_x, double shift_y, double& x, double& y) {
    x = part_of_one(shift_x + (k + 1) * 0.7548776662466927);
    y = part_of_one(shift_y + (k + 1) * 0.5698402909980532);
}

// Another number between 0 and 1 for every pixel, evenly spread among neighbours (J. Jimenez, 2014)
double noise(int x, int y) { return part_of_one(52.9829189 * part_of_one(0.06711056 * x + 0.00583715 * y)); }

struct Tone {
    Rgb light;   // multiplied by the opacity
    double alpha = 0;
};

}  // namespace

Image trace_picture(const Scene& scene, int width, int height, const Task* task, int samples) {
    const Tracer tracer(scene, Tracer::Purpose::picture);
    const Obstacles obstacles(scene);
    const bool shadows = scene.style.occlusion, outlines = scene.style.outlines;
    const double step = scene.view.width / width, reach = static_cast<double>(scene.look.occlusion[0]);
    samples = std::max(samples, 1);
    bool lines = false;   // thin things that a look at the corners of a pixel can miss
    for (const SurfaceLayer& l : scene.surfaces) lines = lines || static_cast<int>(l.look.style[0]) == PV_SURFACE_MESH;
    const std::size_t w = static_cast<std::size_t>(width), h = static_cast<std::size_t>(height);
    std::atomic<std::size_t> rows{0};
    const auto count = [&](double weight, double before) { report(task, before + weight * static_cast<double>(++rows) / static_cast<double>(h)); };

    // ---- what is seen at the corners of the pixels: one with the same at all four has no edge in it
    std::vector<std::uint32_t> seen((w + 1) * (h + 1));
    parallel_for(h + 1, 4, [&](std::size_t b, std::size_t e) {
        Sight s;
        for (std::size_t j = b; j < e; ++j) {
            check(task);
            for (std::size_t i = 0; i <= w; ++i) {
                tracer.look(static_cast<double>(i) * step, static_cast<double>(j) * step, s);
                std::uint32_t code = static_cast<std::uint32_t>(s.solid.part + 1);
                for (const Veil& v : s.veils) code = code * 31 + static_cast<std::uint32_t>(v.part + 1) * 65537;
                seen[j * (w + 1) + i] = code;
            }
            if (j < h) count(0.15, 0);
        }
    });
    rows = 0;

    // ---- the light
    Image im;
    im.width = width;
    im.height = height;
    im.rgba.assign(w * h * 4, 0);
    const Vec3 sun = tracer.sun(), across = perpendicular(sun), over = cross(sun, across);
    parallel_for(h, 2, [&](std::size_t b, std::size_t e) {
        Sight s;
        for (std::size_t j = b; j < e; ++j) {
            check(task);
            for (std::size_t i = 0; i < w; ++i) {
                const std::uint32_t code = seen[j * (w + 1) + i];
                const bool even = !lines && code == seen[j * (w + 1) + i + 1] && code == seen[(j + 1) * (w + 1) + i] && code == seen[(j + 1) * (w + 1) + i + 1];
                const double turn = noise(static_cast<int>(i), static_cast<int>(j)), shift = noise(static_cast<int>(j) + 47, static_cast<int>(i) + 17);
                std::uint8_t* pixel = &im.rgba[4 * (j * w + i)];
                Tone sum;
                if (even && code == 0) {   // nothing but the background
                    if (scene.transparent) continue;
                    sum = {tracer.background((static_cast<double>(j) + 0.5) * step), 1};
                } else {
                    const bool slice = even && scene.slice_place.has_value();
                    const int looks = !even || slice ? samples : std::min(samples, outlines ? 16 : 4), rays = std::max(1, samples / looks);
                    for (int k = 0; k < looks; ++k) {
                        double px, py;
                        spread(k, 0, 0, px, py);
                        const double x = (static_cast<double>(i) + px) * step, y = (static_cast<double>(j) + py) * step;
                        tracer.look(x, y, s);
                        Tone t;
                        if (s.solid.part >= 0) {
                            double open = 1, light = 1;
                            if (shadows) {
                                const Vec3 &n = s.solid.normal, u = perpendicular(n), v = cross(n, u), from = s.solid.at + n * 0.02;
                                double closed = 0, lit = 0;
                                const bool faces = dot(n, sun) > 0;
                                for (int r = 0; r < rays; ++r) {
                                    double a, c;
                                    spread(k * rays + r, turn, shift, a, c);
                                    const double q = std::sqrt(a), angle = 2 * kPi * c;
                                    const Vec3 d = u * (q * std::cos(angle)) + v * (q * std::sin(angle)) + n * std::sqrt(std::max(0.0, 1 - a));
                                    const double way = obstacles.way(from, d, reach, s.solid.body, false) / reach;
                                    if (way < 1) closed += 1 - way * way;
                                    if (!faces) continue;
                                    spread(k * rays + r, shift, turn, a, c);
                                    const double p = kSunWidth * std::sqrt(a), beta = 2 * kPi * c;
                                    if (obstacles.way(from, normalized(sun + across * (p * std::cos(beta)) + over * (p * std::sin(beta))), 1e4, s.solid.body, true) >= 1e4) ++lit;
                                }
                                open = 1 - kOcclusion * closed / rays;
                                light = kSunLeft + (1 - kSunLeft) * lit / rays;
                            }
                            double edge = 0;
                            if (outlines)   // dark where a neighbour is another thing, or far behind (shade_fragment)
                                for (int q = 0; q < 8; ++q) {
                                    const Hit other = tracer.solid(x + 0.9 * std::cos(q * kPi / 4), y + 0.9 * std::sin(q * kPi / 4));
                                    edge += other.part < 0 || other.depth - s.solid.depth > 0.35 || (std::fabs(other.tag - s.solid.tag) > 0.5 && other.depth > s.solid.depth - 0.05);
                                }
                            t = {tracer.shade(s.solid, open, light, y, 1 - 0.92 * clamp(edge / 3, 0, 1)), 1};
                        } else if (!scene.transparent) {
                            t = {tracer.background(y), 1};
                        }
                        for (std::size_t q = s.veils.size(); q-- > 0;) {
                            const Veil& v = s.veils[q];
                            t = {v.light + t.light * (1 - v.alpha), v.alpha + t.alpha * (1 - v.alpha)};
                        }
                        sum = {sum.light + t.light, sum.alpha + t.alpha};
                    }
                    sum = {sum.light * (1.0 / looks), sum.alpha / looks};
                }
                if (!(sum.alpha > 0)) continue;
                const double grain = noise(static_cast<int>(i), static_cast<int>(j)) - 0.5;   // against bands in the gradients
                const double light[3] = {sum.light.r, sum.light.g, sum.light.b};
                for (std::size_t c = 0; c < 3; ++c) pixel[c] = static_cast<std::uint8_t>(clamp(255 * srgb_from_light(clamp(light[c] / sum.alpha, 0, 1)) + grain + 0.5, 0, 255));
                pixel[3] = static_cast<std::uint8_t>(clamp(255 * sum.alpha + 0.5, 0, 255));
            }
            count(0.85, 0.15);
        }
    });
    return im;
}

}  // namespace psiview
