#include "strokes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

#include "psiview/elements.h"
#include "psiview/vector.h"

namespace psiview {

namespace {

constexpr double kPrecise = 0.05;   // of curves, in points
constexpr double kShade = 9.0 / 255;    // between the colours of two pieces of a line

struct Knot {
    Vec3 at;                        // in the axes of the camera
    Rgb light;                      // of the line there
};

double brightness(const Rgb& c) { return srgb_from_light(clamp(0.3 * c.r + 0.6 * c.g + 0.1 * c.b, 0, 1)); }

// The parts of a line that nothing solid hides, in pieces of nearly one colour, as it is seen through what is in front of it
void draw_line(const std::vector<Knot>& line, const Tracer& tracer, Shape style, std::vector<std::pair<double, Shape>>& out) {
    const auto is_seen = [&](const Vec3& p, Point& q) {
        if (!tracer.project(p, q.x, q.y)) return false;
        const Hit hit = tracer.solid(q.x, q.y);
        return hit.part < 0 || -p.z < hit.depth + 0.03;
    };
    std::vector<Point> points;
    Rgb sum;
    double depth = 0, low = 0, high = 0;
    std::size_t count = 0;
    Sight sight;
    const auto finish = [&] {
        if (points.size() > 1) {
            const Rgb c = sum * (1.0 / static_cast<double>(count));
            style.colour = {static_cast<float>(srgb_from_light(clamp(c.r, 0, 1))), static_cast<float>(srgb_from_light(clamp(c.g, 0, 1))), static_cast<float>(srgb_from_light(clamp(c.b, 0, 1)))};
            style.path = {};
            style.path.move(points[0]);
            fit_curves(points, kPrecise, false, style.path);
            out.emplace_back(depth / static_cast<double>(count), style);
        }
        points.clear();
        sum = {};
        depth = 0;
        count = 0;
    };
    const auto add = [&](const Knot& k, const Point& q) {
        tracer.look(q.x, q.y, sight);
        Rgb light = k.light;
        for (std::size_t v = sight.veils.size(); v-- > 0;)
            if (sight.veils[v].depth < -k.at.z - 0.02) light = sight.veils[v].light + light * (1 - sight.veils[v].alpha);
        const double b = brightness(light);
        if (count > 0 && std::max(high, b) - std::min(low, b) > kShade) {   // another colour from here on
            points.push_back(q);
            finish();
        }
        if (count == 0) low = high = b;
        low = std::min(low, b);
        high = std::max(high, b);
        points.push_back(q);
        sum = sum + light;
        depth -= k.at.z;
        ++count;
    };
    bool before = false;
    for (std::size_t k = 0; k < line.size(); ++k) {
        Point q;
        const bool now = is_seen(line[k].at, q);
        if (k > 0 && now != before) {   // the place where it disappears
            double in = now ? 1 : 0, gone = now ? 0 : 1;
            Point edge;
            for (int round = 0; round < 8; ++round) {
                const double t = 0.5 * (in + gone);
                (is_seen(lerp(line[k - 1].at, line[k].at, t), edge) ? in : gone) = t;
            }
            const Knot last{lerp(line[k - 1].at, line[k].at, in), mix(line[k - 1].light, line[k].light, in)};
            if (is_seen(last.at, edge)) add(last, edge);
        }
        if (now) add(line[k], q);
        else finish();
        before = now;
    }
    finish();
}

std::vector<Shape> from_behind(std::vector<std::pair<double, Shape>>& lines) {
    std::stable_sort(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<Shape> out;
    for (auto& [depth, s] : lines) out.push_back(std::move(s));
    return out;
}

}  // namespace

std::vector<std::vector<std::uint32_t>> join(const std::vector<std::array<std::uint32_t, 2>>& pieces, std::size_t points) {
    // two pieces at most at every point; a third one begins another line
    constexpr std::uint32_t none = 0xFFFFFFFFu;
    std::vector<std::array<std::uint32_t, 2>> at(points, {none, none});
    for (std::uint32_t k = 0; k < pieces.size(); ++k)
        for (const std::uint32_t p : pieces[k]) at[p][0] == none ? at[p][0] = k : at[p][1] = at[p][1] == none ? k : at[p][1];
    std::vector<std::uint8_t> used(pieces.size(), 0);
    std::vector<std::vector<std::uint32_t>> lines;
    const auto follow = [&](std::uint32_t point, std::uint32_t piece) {
        std::vector<std::uint32_t> line{point};
        while (piece != none && !used[piece]) {
            used[piece] = 1;
            point = pieces[piece][0] == point ? pieces[piece][1] : pieces[piece][0];
            line.push_back(point);
            piece = at[point][0] == piece ? at[point][1] : at[point][0];
        }
        if (line.size() > 1) lines.push_back(std::move(line));
    };
    for (std::uint32_t p = 0; p < points; ++p)   // from the loose ends
        if (at[p][0] != none && at[p][1] == none) follow(p, at[p][0]);
    for (std::uint32_t k = 0; k < pieces.size(); ++k)
        if (!used[k]) follow(pieces[k][0], k);
    return lines;
}

// Where a surface cuts the planes x, y, z = k * spacing (surface_opaque in shaders.h)
std::vector<Shape> mesh_lines(const Scene& scene, const Tracer& tracer, const Task* task) {
    std::vector<std::pair<double, Shape>> out;
    for (const SurfaceLayer& layer : scene.surfaces) {
        if (static_cast<int>(layer.look.style[0]) != PV_SURFACE_MESH) continue;
        const Mesh& m = *layer.mesh;
        const double spacing = static_cast<double>(layer.look.style[1]);
        const auto three = [](const std::vector<float>& v, std::uint32_t i) { return Vec3{static_cast<double>(v[3 * i]), static_cast<double>(v[3 * i + 1]), static_cast<double>(v[3 * i + 2])}; };
        const Rgb own{light_from_srgb(static_cast<double>(layer.look.colour[0])), light_from_srgb(static_cast<double>(layer.look.colour[1])), light_from_srgb(static_cast<double>(layer.look.colour[2]))};
        for (int axis = 0; axis < 3; ++axis) {
            check(task);
            std::vector<Knot> knots;
            std::vector<std::array<std::uint32_t, 2>> pieces;
            std::unordered_map<std::uint64_t, std::vector<std::pair<int, std::uint32_t>>> known;   // the points on an edge of the mesh
            const auto point = [&](std::uint32_t a, std::uint32_t b, int plane) {
                if (a > b) std::swap(a, b);
                auto& list = known[static_cast<std::uint64_t>(a) << 32 | b];
                for (const auto& [k, number] : list)
                    if (k == plane) return number;
                const Vec3 p = three(m.positions, a), q = three(m.positions, b);
                const double t = (plane * spacing - p[axis]) / (q[axis] - p[axis]);
                Vec3 n = normalized(lerp(three(m.normals, a), three(m.normals, b), t));
                Hit h;
                h.at = tracer.to_camera(lerp(p, q, t));
                h.sight = scene.camera.perspective ? normalized(h.at) : Vec3{0, 0, -1};
                n = scene.camera.state.rotation.rotate(n);
                h.normal = dot(n, h.sight) > 0 ? -n : n;
                h.colour = own;
                if (!layer.colours.empty()) {
                    const auto c = [&](std::size_t k) { return light_from_srgb(((1 - t) * layer.colours[4 * a + k] + t * layer.colours[4 * b + k]) / 255); };
                    h.colour = {c(0), c(1), c(2)};
                }
                h.glow = 0.35;
                double x = 0, y = 0;
                tracer.project(h.at, x, y);
                const std::uint32_t number = static_cast<std::uint32_t>(knots.size());
                knots.push_back({h.at, tracer.shade(h, 1, 1, y)});
                list.emplace_back(plane, number);
                return number;
            };
            for (std::size_t t = 0; t < m.triangles.size(); t += 3) {
                const std::uint32_t* v = &m.triangles[t];
                const double x[3] = {three(m.positions, v[0])[axis] / spacing, three(m.positions, v[1])[axis] / spacing, three(m.positions, v[2])[axis] / spacing};
                const int first = static_cast<int>(std::ceil(std::min({x[0], x[1], x[2]}))), last = static_cast<int>(std::floor(std::max({x[0], x[1], x[2]})));
                if (first > last) continue;
                // a plane that touches the surface draws no line
                const Vec3 n = normalized(three(m.normals, v[0]) + three(m.normals, v[1]) + three(m.normals, v[2]));
                if (std::fabs(n[axis]) > 0.965) continue;
                for (int plane = first; plane <= last; ++plane) {
                    std::array<std::uint32_t, 2> ends{};
                    std::size_t count = 0;
                    for (std::size_t k = 0; k < 3; ++k) {
                        const std::size_t l = (k + 1) % 3;
                        if ((x[k] < plane) != (x[l] < plane) && count < 2) ends[count++] = point(v[k], v[l], plane);
                    }
                    if (count == 2) pieces.push_back(ends);
                }
            }
            Shape style;
            style.kind = Shape::Kind::line;
            style.width = 1.24;
            for (const std::vector<std::uint32_t>& line : join(pieces, knots.size())) {
                std::vector<Knot> p;
                for (const std::uint32_t k : line) p.push_back(knots[k]);
                draw_line(p, tracer, style, out);
            }
        }
    }
    return from_behind(out);
}

// The contours of draw_slice, its nodal lines and its frame
std::vector<Shape> slice_lines(const Scene& scene, const Tracer& tracer, const Task* task) {
    std::vector<std::pair<double, Shape>> out;
    if (!scene.slice_place || !scene.slice) return {};
    const Slice& s = *scene.slice;
    const SliceStyle& style = scene.slice_style;
    const SlicePlane& plane = *scene.slice_place;
    const std::size_t n = static_cast<std::size_t>(s.size);
    const auto space = [&](double column, double row) {
        const double u = 2 * column / static_cast<double>(n - 1) - 1, v = 1 - 2 * row / static_cast<double>(n - 1);
        return tracer.to_camera(plane.centre + (plane.right * u + plane.up * v) * plane.half_width);
    };
    // as wide as in the picture of 700 points, seen from where the camera is
    const double unit = 2 * plane.half_width / 700;
    const auto width_at = [&](const Vec3& p, const Vec3& q, double width) {
        const Vec3 normal = scene.camera.state.rotation.rotate(plane.normal()), across = normalized(cross(normal, q - p)) * (0.5 * width * unit);
        Point a, b;
        if (!tracer.project(p - across, a.x, a.y) || !tracer.project(p + across, b.x, b.y)) return 0.0;
        return length(b - a);
    };
    const auto light = [](const Colour& c) { return Rgb{light_from_srgb(static_cast<double>(c.r)), light_from_srgb(static_cast<double>(c.g)), light_from_srgb(static_cast<double>(c.b))}; };
    const auto value = [&](std::size_t i, std::size_t j) { return static_cast<double>(s.values[j * n + i]); };
    const auto contour = [&](double level, double width, double opacity, const Colour& colour, bool dashed) {
        check(task);
        std::unordered_map<std::uint64_t, std::uint32_t> known;
        std::vector<Vec3> points;
        std::vector<std::array<std::uint32_t, 2>> pieces;
        const auto point = [&](std::size_t i, std::size_t j, bool down) {   // on the edge from (i, j) to the right or down
            const auto [it, fresh] = known.try_emplace(2 * (j * n + i) + down, static_cast<std::uint32_t>(points.size()));
            if (fresh) {
                const double a = value(i, j), b = down ? value(i, j + 1) : value(i + 1, j), t = clamp((level - a) / (b - a), 0, 1);
                points.push_back(space(static_cast<double>(i) + (down ? 0 : t), static_cast<double>(j) + (down ? t : 0)));
            }
            return it->second;
        };
        for (std::size_t j = 0; j + 1 < n; ++j)
            for (std::size_t i = 0; i + 1 < n; ++i) {
                const double v[4] = {value(i, j), value(i + 1, j), value(i + 1, j + 1), value(i, j + 1)};
                const bool in[4] = {v[0] > level, v[1] > level, v[2] > level, v[3] > level};
                const int count = in[0] + in[1] + in[2] + in[3];
                if (count == 0 || count == 4) continue;
                // no nodal line where there is nothing but noise
                if (dashed && std::max({v[0], v[1], v[2], v[3]}) - std::min({v[0], v[1], v[2], v[3]}) < 1e-5 * style.level) continue;
                const auto side = [&](int k) { return k == 0 ? point(i, j, false) : (k == 1 ? point(i + 1, j, true) : (k == 2 ? point(i, j + 1, false) : point(i, j, true))); };
                for (int k = 0; k < 4; ++k) {
                    if (in[k] || !in[(k + 1) % 4]) continue;
                    int e = k + 1;
                    while (in[(e + 1) % 4]) ++e;
                    pieces.push_back({side(k), side(e % 4)});
                }
            }
        Shape shape;
        shape.kind = Shape::Kind::line;
        shape.opacity = opacity * style.opacity;
        for (const std::vector<std::uint32_t>& line : join(pieces, points.size())) {
            if (line.size() < 4) continue;
            std::vector<Knot> p;
            double sum = 0;
            for (std::size_t k = 0; k < line.size(); ++k) {
                p.push_back({points[line[k]], light(colour)});
                if (k > 0) sum += width_at(points[line[k - 1]], points[line[k]], width);
            }
            shape.width = std::max(0.1, sum / static_cast<double>(line.size() - 1));
            if (dashed) shape.dashes = {6 * shape.width, 5 * shape.width};
            draw_line(p, tracer, shape, out);
        }
    };
    if (style.contours) {
        for (int k = -2; k <= 5; ++k)
            for (const double sign : {1.0, -1.0}) {
                if (sign < 0 && !s.is_signed) continue;
                const double level = sign * style.level * std::pow(2.0, k);
                if (std::fabs(level) <= s.largest) contour(level, k == 0 ? 2.6 : 1.1, k == 0 ? 0.95 : 0.70, slice_line(level, style), false);
            }
        if (s.is_signed) contour(0, 1.1, 0.6, slice_ink(style), true);
    }
    // the frame, inside the edge
    const double inset = 1.1 / 700 * static_cast<double>(n - 1), far = static_cast<double>(n - 1) - inset;
    const std::array<std::array<double, 2>, 5> corners{{{inset, inset}, {far, inset}, {far, far}, {inset, far}, {inset, inset}}};
    Shape frame;
    frame.kind = Shape::Kind::line;
    frame.opacity = 0.5 * style.opacity;
    for (std::size_t k = 0; k < 4; ++k) {
        std::vector<Knot> p;
        for (int i = 0; i <= 60; ++i) p.push_back({space(corners[k][0] + (corners[k + 1][0] - corners[k][0]) * i / 60, corners[k][1] + (corners[k + 1][1] - corners[k][1]) * i / 60), light(slice_ink(style))});
        frame.width = std::max(0.1, 0.5 * (width_at(p[0].at, p[1].at, 2.2) + width_at(p[59].at, p[60].at, 2.2)));
        draw_line(p, tracer, frame, out);
    }
    return from_behind(out);
}

}  // namespace psiview
