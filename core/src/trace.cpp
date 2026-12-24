#include "psiview/trace.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "psiview/elements.h"

namespace psiview {

namespace {

constexpr double kMargin = 16;       // around the picture, in points: a drawing looks a little beyond its edge
constexpr double kMeshLine = 0.62;   // half the width of the lines of the mesh style, in points

inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }

Rgb light_of(const float* c) { return {light_from_srgb(static_cast<double>(c[0])), light_from_srgb(static_cast<double>(c[1])), light_from_srgb(static_cast<double>(c[2]))}; }
Vec3 vec(const float* v) { return {static_cast<double>(v[0]), static_cast<double>(v[1]), static_cast<double>(v[2])}; }
Rgb rgb(const float* v) { return {static_cast<double>(v[0]), static_cast<double>(v[1]), static_cast<double>(v[2])}; }

int look_of(const SurfaceLayer& l) { return static_cast<int>(l.look.style[0]); }

// On which side of the line from a to b the place (x, y) lies, as twice the area of the triangle. Never 0: a place on the line
// counts as moved a little to the right and, much less, down. So exactly one of two triangles at an edge is met, and a line of
// sight goes into a closed surface as often as out of it.
template <class Corner>
double side(const Corner& a, const Corner& b, double x, double y) {
    const bool turned = b.x < a.x || (b.x == a.x && b.y < a.y);   // the same arithmetic for both triangles
    const Corner &p = turned ? b : a, &q = turned ? a : b;
    const double dx = q.x - p.x, dy = q.y - p.y;
    double s = dx * (y - p.y) - dy * (x - p.x);
    if (s == 0) s = (dy != 0 ? dy < 0 : dx > 0) ? 1e-200 : -1e-200;
    return turned ? -s : s;
}

// 1: the front of the triangle is seen at (x, y), -1: its back, 0: it is not there. The weights of the corners in space.
template <class Corner>
int triangle(const Corner& a, const Corner& b, const Corner& c, double x, double y, double w[3]) {
    const double sa = side(b, c, x, y), sb = side(c, a, x, y), sc = side(a, b, x, y);
    const bool front = sa < 0;   // y runs down
    if (front != (sb < 0) || front != (sc < 0) || a.w == 0 || b.w == 0 || c.w == 0) return 0;
    w[0] = sa * a.w;
    w[1] = sb * b.w;
    w[2] = sc * c.w;
    const double sum = w[0] + w[1] + w[2];
    if (!(std::fabs(sum) > 1e-190)) return 0;
    for (int k = 0; k < 3; ++k) w[k] /= sum;
    return front ? 1 : -1;
}

}  // namespace

// ------------------------------------------------------------------------------------- lines of sight

Tracer::Tracer(const Scene& s, Purpose purpose) : scene_(s), purpose_(purpose), perspective_(s.camera.perspective) {
    const pv_uniforms& u = s.look;
    near_ = static_cast<double>(u.projection[14]) / static_cast<double>(u.projection[10]);
    const Ray first = s.camera.ray(0, 0, s.view), last = s.camera.ray(s.view.width, s.view.height, s.view);
    const auto plane = [&](const Ray& r) { return perspective_ ? Vec3{r.direction.x / -r.direction.z, r.direction.y / -r.direction.z, 0} : r.origin; };
    const Vec3 a = plane(first), b = plane(last);
    ax_ = (b.x - a.x) / s.view.width;
    bx_ = a.x;
    ay_ = (b.y - a.y) / s.view.height;
    by_ = a.y;
    key_ = vec(u.key_light);
    fill_ = vec(u.fill_light);
    rim_ = vec(u.rim_light);
    top_ = rgb(u.background_top);
    bottom_ = rgb(u.background_bottom);

    for (const pv_sphere& p : s.spheres) {
        centres_.push_back(to_camera(vec(p.centre)));
        sphere_colours_.push_back(light_of(p.colour));
    }
    for (const pv_cylinder& p : s.bars) {
        ends_.push_back(to_camera(vec(p.a)));
        ends_.push_back(to_camera(vec(p.b)));
        bar_colours_.push_back(light_of(p.colour_a));
        bar_colours_.push_back(light_of(p.colour_b));
    }
    for (const pv_vertex& p : s.heads) head_corners_.push_back(corner(vec(p.position)));
    for (std::size_t k = 0; k < s.heads.size(); k += 3) head_colours_.push_back(light_of(s.heads[k].colour));
    for (const SurfaceLayer& l : s.surfaces) {
        std::vector<Corner> c(l.mesh->vertex_count());
        for (std::size_t i = 0; i < c.size(); ++i) c[i] = corner(vec(&l.mesh->positions[3 * i]));
        corners_.push_back(std::move(c));
        surface_colours_.push_back(light_of(l.look.colour));
    }
    for (const pv_sphere& p : s.halos) halo_centres_.push_back(to_camera(vec(p.centre)));
    bar_part_ = static_cast<int>(s.spheres.size());
    head_part_ = bar_part_ + 4 * static_cast<int>(s.bars.size());
    surface_part_ = head_part_ + 2 * static_cast<int>(s.heads.size() / 3 / Scene::kHeadTriangles + 1);
    sort_into_cells();
}

Tracer::Corner Tracer::corner(const Vec3& world) const {
    const Vec3 p = to_camera(world);
    Corner c;
    c.depth = -p.z;
    if (!project(p, c.x, c.y)) return c;
    c.w = perspective_ ? 1 / c.depth : 1;
    return c;
}

bool Tracer::project(const Vec3& p, double& x, double& y) const {
    const double depth = -p.z;
    if (!(depth > near_)) return false;
    const double f = perspective_ ? 1 / depth : 1;
    x = (p.x * f - bx_) / ax_;
    y = (p.y * f - by_) / ay_;
    return true;
}

Ray Tracer::ray(double x, double y) const {
    const double a = ax_ * x + bx_, b = ay_ * y + by_;
    if (perspective_) return {{0, 0, 0}, normalized({a, b, -1})};
    return {{a, b, 0}, {0, 0, -1}};
}

// Which things may be seen in which part of the picture
void Tracer::sort_into_cells() {
    const double width = scene_.view.width + 2 * kMargin, height = scene_.view.height + 2 * kMargin;
    begins_ = {0};
    const auto add = [&](std::size_t n) { begins_.push_back(begins_.back() + static_cast<std::uint32_t>(n)); };
    add(scene_.spheres.size());
    add(scene_.bars.size());
    add(scene_.heads.size() / 3);
    for (const SurfaceLayer& l : scene_.surfaces) add(l.mesh->triangle_count());
    add(scene_.halos.size());
    const std::size_t n = begins_.back();
    cell_ = std::sqrt(width * height / clamp(0.7 * static_cast<double>(n), 2000, 2e6));
    columns_ = static_cast<int>(width / cell_) + 1;
    rows_ = static_cast<int>(height / cell_) + 1;

    struct Range {
        int x0 = 0, x1 = -1, y0 = 0, y1 = -1;
    };
    std::vector<Range> ranges;
    ranges.reserve(n);
    const auto put = [&](double x0, double x1, double y0, double y1) {
        Range r;
        if (x1 >= -kMargin && y1 >= -kMargin && x0 <= width - kMargin && y0 <= height - kMargin) {
            const auto cell = [&](double x, int count) { return static_cast<int>(clamp((x + kMargin) / cell_, 0, count - 1)); };
            r = {cell(x0, columns_), cell(x1, columns_), cell(y0, rows_), cell(y1, rows_)};
        }
        ranges.push_back(r);
    };
    // the shadow of a ball on the plane of the picture, along x or y
    const auto extent = [&](double c, double depth, double r, double a, double b, double& low, double& high) {
        double lo = c - r, hi = c + r;
        if (perspective_) {
            if (depth - r <= near_) {   // around the camera
                low = -1e9;
                high = 1e9;
                return;
            }
            const double q = depth * depth - r * r, root = r * std::sqrt(c * c + q);
            lo = (c * depth - root) / q;
            hi = (c * depth + root) / q;
        }
        low = std::min((lo - b) / a, (hi - b) / a) - 1e-6;
        high = std::max((lo - b) / a, (hi - b) / a) + 1e-6;
    };
    const auto ball = [&](const Vec3& c, double r, double box[4]) {
        extent(c.x, -c.z, r, ax_, bx_, box[0], box[1]);
        extent(c.y, -c.z, r, ay_, by_, box[2], box[3]);
    };
    const auto corners = [&](const Corner& a, const Corner& b, const Corner& c) {
        if (a.w == 0 || b.w == 0 || c.w == 0) ranges.push_back({});
        else put(std::min({a.x, b.x, c.x}), std::max({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::max({a.y, b.y, c.y}));
    };
    double p[4], q[4];
    for (std::size_t k = 0; k < centres_.size(); ++k) {
        ball(centres_[k], static_cast<double>(scene_.spheres[k].radius), p);
        put(p[0], p[1], p[2], p[3]);
    }
    for (std::size_t k = 0; k < scene_.bars.size(); ++k) {   // between the balls at its ends
        ball(ends_[2 * k], static_cast<double>(scene_.bars[k].radius), p);
        ball(ends_[2 * k + 1], static_cast<double>(scene_.bars[k].radius), q);
        put(std::min(p[0], q[0]), std::max(p[1], q[1]), std::min(p[2], q[2]), std::max(p[3], q[3]));
    }
    for (std::size_t k = 0; k + 2 < head_corners_.size(); k += 3) corners(head_corners_[k], head_corners_[k + 1], head_corners_[k + 2]);
    for (std::size_t l = 0; l < corners_.size(); ++l) {
        const std::vector<std::uint32_t>& t = scene_.surfaces[l].mesh->triangles;
        for (std::size_t k = 0; k < t.size(); k += 3) corners(corners_[l][t[k]], corners_[l][t[k + 1]], corners_[l][t[k + 2]]);
    }
    for (std::size_t k = 0; k < halo_centres_.size(); ++k) {
        ball(halo_centres_[k], static_cast<double>(scene_.halos[k].radius), p);
        put(p[0], p[1], p[2], p[3]);
    }

    first_.assign(idx(columns_) * idx(rows_) + 1, 0);
    for (const Range& r : ranges)
        for (int j = r.y0; j <= r.y1; ++j)
            for (int i = r.x0; i <= r.x1; ++i) ++first_[idx(j) * idx(columns_) + idx(i) + 1];
    for (std::size_t k = 1; k < first_.size(); ++k) first_[k] += first_[k - 1];
    things_.resize(first_.back());
    std::vector<std::uint32_t> at(first_.begin(), first_.end() - 1);
    for (std::size_t k = 0; k < ranges.size(); ++k)
        for (int j = ranges[k].y0; j <= ranges[k].y1; ++j)
            for (int i = ranges[k].x0; i <= ranges[k].x1; ++i) things_[at[idx(j) * idx(columns_) + idx(i)]++] = static_cast<std::uint32_t>(k);
}

bool Tracer::sphere(const Vec3& centre, double radius, const Ray& ray, double& t) const {
    const Vec3 c = centre - ray.origin;
    const double b = dot(c, ray.direction), h = radius * radius - length2(c - ray.direction * b);
    if (h < 0) return false;
    t = b - std::sqrt(h);
    return true;
}

// A round bar with flat ends, after I. Quilez
bool Tracer::bar(std::size_t k, const Ray& ray, Hit& hit) const {
    const pv_cylinder& c = scene_.bars[k];
    const double r = static_cast<double>(c.radius);
    const Vec3 &a = ends_[2 * k], axis = ends_[2 * k + 1] - a, oc = ray.origin - a, &d = ray.direction;
    const double aa = length2(axis), ad = dot(axis, d), ao = dot(axis, oc);
    const double k2 = aa - ad * ad, k1 = aa * dot(oc, d) - ao * ad, k0 = aa * length2(oc) - ao * ao - r * r * aa;
    double h = k1 * k1 - k2 * k0;
    if (h < 0) return false;
    h = std::sqrt(h);
    double t = (-k1 - h) / std::max(k2, 1e-12), y = ao + t * ad;
    Vec3 n;
    bool end = false;
    if (y > 0 && y < aa) {
        n = (oc + d * t - axis * (y / aa)) / r;
    } else {
        end = true;
        const double sign = y < 0 ? -1 : 1;
        t = ((y < 0 ? 0 : aa) - ao) / ad;
        if (!(std::fabs(k1 + k2 * t) < h)) return false;
        n = axis * (sign / std::sqrt(aa));
        y = y < 0 ? 0 : aa;
    }
    const Vec3 at = ray.origin + d * t;
    const double depth = -at.z;
    if (!(depth > near_) || depth >= hit.depth) return false;
    const Rgb &first = bar_colours_[2 * k], &other = bar_colours_[2 * k + 1];
    const bool second = !(y < 0.5 * aa) && !(first.r == other.r && first.g == other.g && first.b == other.b);
    hit.depth = depth;
    hit.at = at;
    hit.normal = n;
    hit.colour = bar_colours_[2 * k + (second ? 1 : 0)];
    hit.glow = static_cast<double>(c.glow);
    hit.tag = static_cast<double>(c.tag);
    hit.part = bar_part(static_cast<int>(k)) + (second ? 1 : 0) + (end ? 2 : 0);
    hit.body = static_cast<int>(scene_.spheres.size() + k);
    return true;
}

std::size_t Tracer::cell_at(double x, double y) const {
    const int column = static_cast<int>(clamp((x + kMargin) / cell_, 0, columns_ - 1)), row = static_cast<int>(clamp((y + kMargin) / cell_, 0, rows_ - 1));
    return idx(row) * idx(columns_) + idx(column);
}

Hit Tracer::solid(double x, double y) const {
    Hit hit;
    const Ray r = ray(x, y);
    const std::size_t cell = cell_at(x, y);
    const std::uint32_t *p = things_.data() + first_[cell], *end = things_.data() + first_[cell + 1];
    double w[3];
    for (; p != end && *p < begins_[1]; ++p) {
        double t;
        if (!sphere(centres_[*p], static_cast<double>(scene_.spheres[*p].radius), r, t)) continue;
        const Vec3 at = r.origin + r.direction * t;
        if (-at.z >= hit.depth || !(-at.z > near_)) continue;
        const pv_sphere& q = scene_.spheres[*p];
        hit.depth = -at.z;
        hit.at = at;
        hit.normal = (at - centres_[*p]) / static_cast<double>(q.radius);
        hit.colour = sphere_colours_[*p];
        hit.glow = static_cast<double>(q.glow);
        hit.tag = static_cast<double>(q.tag);
        hit.part = hit.body = static_cast<int>(*p);
    }
    for (; p != end && *p < begins_[2]; ++p) bar(*p - begins_[1], r, hit);
    const auto depth_of = [&](const Corner& a, const Corner& b, const Corner& c) { return w[0] * a.depth + w[1] * b.depth + w[2] * c.depth; };
    const auto place_at = [&](double depth) { return perspective_ ? r.direction * (depth / -r.direction.z) : r.origin + r.direction * depth; };
    for (; p != end && *p < begins_[3]; ++p) {
        const std::size_t t = *p - begins_[2];
        const Corner *c = &head_corners_[3 * t];
        if (!triangle(c[0], c[1], c[2], x, y, w)) continue;
        const double depth = depth_of(c[0], c[1], c[2]);
        if (depth >= hit.depth) continue;
        const pv_vertex* v = &scene_.heads[3 * t];
        hit.depth = depth;
        hit.at = place_at(depth);
        hit.normal = normalized(scene_.camera.state.rotation.rotate(vec(v[0].normal) * w[0] + vec(v[1].normal) * w[1] + vec(v[2].normal) * w[2]));
        hit.colour = head_colours_[t];
        hit.glow = static_cast<double>(v->glow);
        hit.tag = static_cast<double>(v->tag);
        hit.part = head_part(static_cast<int>(t) / Scene::kHeadTriangles) + static_cast<int>(t % 2);
        hit.body = -1;
    }
    const bool drawing = purpose_ == Purpose::drawing;
    for (std::size_t l = 0; l < corners_.size(); ++l) {
        const SurfaceLayer& layer = scene_.surfaces[l];
        const int look = look_of(layer);
        const std::uint32_t first = begins_[3 + l], last = begins_[4 + l];
        if (look == PV_SURFACE_GLASS || (look == PV_SURFACE_MESH && drawing)) {
            while (p != end && *p < last) ++p;
            continue;
        }
        const Mesh& m = *layer.mesh;
        const auto direction = [&](std::size_t i) { return vec(&m.normals[3 * i]); };
        const auto position = [&](std::size_t i) { return vec(&m.positions[3 * i]); };
        int passes = 0;
        bool front = false;
        for (; p != end && *p < last; ++p) {
            const std::uint32_t* v = &m.triangles[3 * static_cast<std::size_t>(*p - first)];
            const Corner &a = corners_[l][v[0]], &b = corners_[l][v[1]], &c = corners_[l][v[2]];
            if (!triangle(a, b, c, x, y, w)) continue;
            ++passes;
            const double depth = depth_of(a, b, c);
            if (depth >= hit.depth) continue;
            Vec3 n = normalized(direction(v[0]) * w[0] + direction(v[1]) * w[1] + direction(v[2]) * w[2]);
            if (look == PV_SURFACE_MESH) {
                // lines where the surface cuts the planes x, y, z = k * spacing; a plane that touches it draws none
                const double spacing = static_cast<double>(layer.look.style[1]);
                const auto place = [&](const double u[3]) { return (position(v[0]) * u[0] + position(v[1]) * u[1] + position(v[2]) * u[2]) / spacing; };
                const auto beside = [&](double px, double py) {   // on the plane of the triangle, also outside of it
                    double u[3] = {side(b, c, px, py) * a.w, side(c, a, px, py) * b.w, side(a, b, px, py) * c.w};
                    const double sum = u[0] + u[1] + u[2];
                    for (double& q : u) q /= sum;
                    return place(u);
                };
                const Vec3 q = place(w), dx = beside(x + 1, y) - q, dy = beside(x, y + 1) - q;
                bool on = false;
                for (int k = 0; k < 3; ++k)
                    on = on || (std::fabs(n[k]) < 0.965 && std::fabs(q[k] - std::round(q[k])) <= kMeshLine * (std::fabs(dx[k]) + std::fabs(dy[k]) + 1e-6));
                if (!on) continue;
            }
            n = scene_.camera.state.rotation.rotate(n);
            if (dot(n, r.direction) > 0) n = -n;
            hit.depth = depth;
            hit.at = place_at(depth);
            hit.normal = n;
            if (layer.colours.empty()) {
                hit.colour = surface_colours_[l];
            } else {
                float mean[3];
                for (std::size_t k = 0; k < 3; ++k) mean[k] = static_cast<float>((w[0] * layer.colours[4 * v[0] + k] + w[1] * layer.colours[4 * v[1] + k] + w[2] * layer.colours[4 * v[2] + k]) / 255);
                hit.colour = light_of(mean);
            }
            hit.glow = look == PV_SURFACE_MESH ? 0.35 : 0;
            hit.tag = -3;
            hit.body = -1;
            front = true;
        }
        // another part where the surface passes in front of itself: the line of sight meets it more often
        if (front) hit.part = surface_part(static_cast<int>(l)) + std::min(passes, 15);
    }
    if (hit.part >= 0) hit.sight = r.direction;
    return hit;
}

void Tracer::look(double x, double y, Sight& s) const {
    s.solid = solid(x, y);
    s.veils.clear();
    const bool drawing = purpose_ == Purpose::drawing;
    const double limit = drawing ? 1e300 : s.solid.depth;
    const Ray r = ray(x, y);
    const auto place_at = [&](double depth) { return perspective_ ? r.direction * (depth / -r.direction.z) : r.origin + r.direction * depth; };
    const std::size_t cell = cell_at(x, y);
    const std::uint32_t *p = things_.data() + first_[cell], *end = things_.data() + first_[cell + 1];
    double w[3];
    while (p != end && *p < begins_[3]) ++p;
    for (std::size_t l = 0; l < corners_.size(); ++l) {
        const SurfaceLayer& layer = scene_.surfaces[l];
        const std::uint32_t first = begins_[3 + l], last = begins_[4 + l];
        if (look_of(layer) != PV_SURFACE_GLASS) {
            while (p != end && *p < last) ++p;
            continue;
        }
        const Mesh& m = *layer.mesh;
        for (; p != end && *p < last; ++p) {
            const std::uint32_t* v = &m.triangles[3 * static_cast<std::size_t>(*p - first)];
            const Corner &a = corners_[l][v[0]], &b = corners_[l][v[1]], &c = corners_[l][v[2]];
            const int seen = triangle(a, b, c, x, y, w);
            if (!seen) continue;
            const double depth = w[0] * a.depth + w[1] * b.depth + w[2] * c.depth;
            if (depth >= limit) continue;
            Vec3 n;
            for (std::size_t k = 0; k < 3; ++k) n += vec(&m.normals[3 * static_cast<std::size_t>(v[k])]) * w[k];
            Rgb base = surface_colours_[l];
            if (!layer.colours.empty()) {
                float mean[3];
                for (std::size_t k = 0; k < 3; ++k) mean[k] = static_cast<float>((w[0] * layer.colours[4 * v[0] + k] + w[1] * layer.colours[4 * v[1] + k] + w[2] * layer.colours[4 * v[2] + k]) / 255);
                base = light_of(mean);
            }
            s.veils.push_back(glass(layer, static_cast<int>(l), base, place_at(depth), scene_.camera.state.rotation.rotate(normalized(n)), seen > 0, r.direction, y));
        }
    }
    for (; p != end; ++p) {
        const std::size_t k = *p - begins_[begins_.size() - 2];
        const pv_sphere& q = scene_.halos[k];
        double t;
        if (!sphere(halo_centres_[k], static_cast<double>(q.radius), r, t)) continue;
        const Vec3 at = r.origin + r.direction * t, n = (at - halo_centres_[k]) / static_cast<double>(q.radius);
        if (-at.z >= limit || !(-at.z > near_)) continue;
        const double edge = std::pow(clamp(1 + dot(n, r.direction), 0, 1), 1.6), alpha = clamp(static_cast<double>(q.colour[3]) * (0.55 + 1.3 * edge), 0, 1);
        s.veils.push_back({-at.z, light_of(q.colour) * ((0.75 + 0.5 * edge) * alpha), alpha, halo_part(static_cast<int>(k))});
    }
    if (scene_.slice_place) {
        const SlicePlane& plane = *scene_.slice_place;
        const Quat& turn = scene_.camera.state.rotation;
        const Vec3 c = to_camera(plane.centre), right = turn.rotate(plane.right), up = turn.rotate(plane.up), n = cross(right, up);
        const double along = dot(r.direction, n);
        const Vec3 at = r.origin + r.direction * (dot(c - r.origin, n) / along);
        const double u = 0.5 * dot(at - c, right) / plane.half_width + 0.5, v = 0.5 - 0.5 * dot(at - c, up) / plane.half_width;
        if (std::fabs(along) > 1e-9 && u >= 0 && u <= 1 && v >= 0 && v <= 1 && -at.z > near_ && -at.z < limit) {
            // between four values of the function, or four pixels of its picture
            const int size = drawing ? scene_.slice->size : scene_.slice_image.width;
            const double px = drawing ? u * (size - 1) : clamp(u * size - 0.5, 0, size - 1), py = drawing ? v * (size - 1) : clamp(v * size - 0.5, 0, size - 1);
            const int x0 = std::min(static_cast<int>(px), size - 2), y0 = std::min(static_cast<int>(py), size - 2);
            const double fx = px - x0, fy = py - y0, weights[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
            double colour[3] = {0, 0, 0}, alpha = 0, value = 0;
            for (std::size_t k = 0; k < 4; ++k) {
                const std::size_t i = (idx(y0) + k / 2) * idx(size) + idx(x0) + k % 2;
                if (drawing) {
                    value += weights[k] * static_cast<double>(scene_.slice->values[i]);
                } else {
                    for (std::size_t j = 0; j < 3; ++j) colour[j] += weights[k] * scene_.slice_image.rgba[4 * i + j] / 255.0;
                    alpha += weights[k] * scene_.slice_image.rgba[4 * i + 3] / 255.0;
                }
            }
            if (drawing) {
                const Colour f = slice_fill(value, scene_.slice_style, alpha);
                colour[0] = static_cast<double>(f.r);
                colour[1] = static_cast<double>(f.g);
                colour[2] = static_cast<double>(f.b);
            }
            s.veils.push_back({-at.z, Rgb{light_from_srgb(colour[0]), light_from_srgb(colour[1]), light_from_srgb(colour[2])} * alpha, alpha, kSlicePart});
        }
    }
    for (std::size_t i = 1; i < s.veils.size(); ++i)   // they are few
        for (std::size_t j = i; j > 0 && s.veils[j].depth < s.veils[j - 1].depth; --j) std::swap(s.veils[j], s.veils[j - 1]);
}

// ------------------------------------------------------------------------------------- light

Rgb Tracer::background(double y) const { return mix(bottom_, top_, smoothstep(1 - y / scene_.view.height)); }

double Tracer::fog(double distance) const {
    const float* f = scene_.look.fog;
    return 0.72 * static_cast<double>(f[2]) * clamp((distance - static_cast<double>(f[0])) / std::max(static_cast<double>(f[1] - f[0]), 1e-3), 0, 1);
}

Rgb Tracer::lit(const Rgb& albedo, const Vec3& n, const Vec3& v, double open, double sun, double& highlight) const {
    const pv_uniforms& u = scene_.look;
    const double sky = static_cast<double>(u.ambient[1]) + static_cast<double>(u.ambient[0] - u.ambient[1]) * (0.5 * n.y + 0.5);
    const double key = static_cast<double>(u.key_light[3]) * std::max(dot(n, key_), 0.0) * sun;
    const double fill = static_cast<double>(u.fill_light[3]) * std::max(dot(n, fill_), 0.0);
    const double edge = std::pow(clamp(1 - dot(n, v), 0, 1), 3);
    const double rim = static_cast<double>(u.rim_light[3]) * std::max(dot(n, rim_), 0.0) * 1.5 + 0.10 * edge;
    highlight = static_cast<double>(u.ambient[2]) * std::pow(std::max(dot(n, normalized(key_ + v)), 0.0), static_cast<double>(u.ambient[3])) * open * sun + 0.04 * edge * open;
    return albedo * (sky * open + key + (fill + rim) * open);
}

Rgb Tracer::shade(const Hit& hit, double open, double sun, double y, double ink) const {
    double highlight;
    Rgb light = lit(hit.colour, hit.normal, -hit.sight, open, sun, highlight);
    light = mix(light + Rgb{1, 1, 1} * (highlight * (1 - hit.glow)), hit.colour, hit.glow);
    return mix(light * ink, background(y), fog(distance_of(hit.at)));
}

// Clear where one looks straight through it, dense at the rim
Veil Tracer::glass(const SurfaceLayer& layer, int number, const Rgb& base, const Vec3& at, Vec3 n, bool near, const Vec3& direction, double y) const {
    if (!near) n = -n;
    const Vec3 v = -direction;
    const double edge = std::pow(1 - clamp(dot(n, v), 0, 1), 2.2), body = static_cast<double>(layer.look.colour[3]);
    double alpha = near ? body + (1 - body) * 0.62 * edge : body * 0.55 + 0.30 * edge * (1 - body), highlight;
    Rgb c = lit(base, n, v, 1, 1, highlight);
    c = c + (Rgb{0.25, 0.25, 0.25} + base * 0.75) * (edge * 0.42 * smoothstep((dot(n, key_) + 0.4) / 1.3));
    highlight *= near ? 1.5 : 0.25;
    c = c * alpha + Rgb{1, 1, 1} * highlight;
    alpha = clamp(alpha + 0.6 * highlight, 0, 1);
    return {-at.z, mix(c, background(y) * alpha, fog(distance_of(at))), alpha, veil_part(number, near)};
}

// ------------------------------------------------------------------------------------- what is in the way

Obstacles::Obstacles(const Scene& s) {
    std::vector<Box> boxes;
    const auto add = [&](const Thing& t, const std::vector<Vec3>& points) {
        Box b;
        for (const Vec3& p : points) b.add(p);
        b.grow(t.radius + 1e-4);
        boxes.push_back(b);
        things_.push_back(t);
    };
    const auto place = [&](const float* p) { return s.camera.to_camera(vec(p)); };
    for (std::size_t k = 0; k < s.spheres.size(); ++k) {
        Thing t;
        t.a = place(s.spheres[k].centre);
        t.radius = static_cast<double>(s.spheres[k].radius);
        t.body = static_cast<int>(k);
        add(t, {t.a});
    }
    for (std::size_t k = 0; k < s.bars.size(); ++k) {
        if (s.bars[k].glow > 0.5f) continue;   // the dashes of a measurement throw no shadow
        Thing t;
        t.a = place(s.bars[k].a);
        t.b = place(s.bars[k].b);
        t.radius = static_cast<double>(s.bars[k].radius);
        t.body = static_cast<int>(s.spheres.size() + k);
        t.is_bar = true;
        add(t, {t.a, t.b});
    }
    const auto triangle = [&](const float* a, const float* b, const float* c) {
        Thing t;
        t.a = place(a);
        t.b = place(b);
        t.c = place(c);
        add(t, {t.a, t.b, t.c});
    };
    for (std::size_t k = 0; k + 2 < s.heads.size(); k += 3) triangle(s.heads[k].position, s.heads[k + 1].position, s.heads[k + 2].position);
    for (const SurfaceLayer& l : s.surfaces) {
        if (look_of(l) != PV_SURFACE_SOLID) continue;
        const std::vector<std::uint32_t>& t = l.mesh->triangles;
        const float* p = l.mesh->positions.data();
        for (std::size_t k = 0; k < t.size(); k += 3) triangle(p + 3 * t[k], p + 3 * t[k + 1], p + 3 * t[k + 2]);
    }
    if (things_.empty()) return;
    nodes_.reserve(things_.size());
    nodes_.emplace_back();
    nodes_[0].count = static_cast<std::uint32_t>(things_.size());
    std::vector<std::uint32_t> open{0};
    while (!open.empty()) {
        const std::uint32_t k = open.back();
        open.pop_back();
        split(k, boxes);
        if (nodes_[k].count == 0) {
            open.push_back(nodes_[k].first);
            open.push_back(nodes_[k].first + 1);
        }
    }
}

// Cuts a node in two where that saves most tests (surface area heuristic, in twelve bins along every axis)
void Obstacles::split(std::uint32_t number, std::vector<Box>& boxes) {
    const std::size_t first = nodes_[number].first, count = nodes_[number].count;
    Box all, centres;
    for (std::size_t k = first; k < first + count; ++k) {
        all.add(boxes[k].lo);
        all.add(boxes[k].hi);
        centres.add(boxes[k].centre());
    }
    for (int k = 0; k < 3; ++k) {
        nodes_[number].lo[k] = std::nextafter(static_cast<float>(all.lo[k]), -std::numeric_limits<float>::max());
        nodes_[number].hi[k] = std::nextafter(static_cast<float>(all.hi[k]), std::numeric_limits<float>::max());
    }
    if (count <= 2) return;
    constexpr int kBins = 12;
    const auto area = [](const Box& b) {
        if (b.empty()) return 0.0;
        const Vec3 s = b.size();
        return s.x * s.y + s.y * s.z + s.z * s.x;
    };
    double best = area(all) * static_cast<double>(count);
    int axis = -1, cut = 0;
    const Vec3 size = centres.size();
    const auto bin = [&](const Box& b, int a) { return std::min(kBins - 1, static_cast<int>((b.centre()[a] - centres.lo[a]) / size[a] * kBins)); };
    for (int a = 0; a < 3; ++a) {
        if (!(size[a] > 1e-9)) continue;
        std::array<Box, kBins> box;
        std::array<std::size_t, kBins> n{};
        for (std::size_t k = first; k < first + count; ++k) {
            const std::size_t b = idx(bin(boxes[k], a));
            box[b].add(boxes[k].lo);
            box[b].add(boxes[k].hi);
            ++n[b];
        }
        std::array<double, kBins> right{};
        Box sum;
        std::size_t m = 0;
        for (std::size_t b = kBins - 1; b > 0; --b) {
            if (n[b]) {
                sum.add(box[b].lo);
                sum.add(box[b].hi);
            }
            m += n[b];
            right[b] = area(sum) * static_cast<double>(m);
        }
        sum = {};
        m = 0;
        for (std::size_t b = 0; b + 1 < kBins; ++b) {
            if (n[b]) {
                sum.add(box[b].lo);
                sum.add(box[b].hi);
            }
            m += n[b];
            const double cost = area(sum) * static_cast<double>(m) + right[b + 1];
            if (m > 0 && m < count && cost < best) {
                best = cost;
                axis = a;
                cut = static_cast<int>(b);
            }
        }
    }
    if (axis < 0) {
        if (count <= 8) return;
        // many in one place: in halves
        axis = 0;
        cut = -1;
    }
    std::size_t middle = first;
    for (std::size_t k = first; k < first + count; ++k)
        if (cut < 0 ? k < first + count / 2 : bin(boxes[k], axis) <= cut) {
            std::swap(boxes[k], boxes[middle]);
            std::swap(things_[k], things_[middle]);
            ++middle;
        }
    const std::uint32_t child = static_cast<std::uint32_t>(nodes_.size());
    Node a, b;
    a.first = static_cast<std::uint32_t>(first);
    a.count = static_cast<std::uint32_t>(middle - first);
    b.first = static_cast<std::uint32_t>(middle);
    b.count = static_cast<std::uint32_t>(first + count - middle);
    nodes_.push_back(a);
    nodes_.push_back(b);
    nodes_[number].first = child;
    nodes_[number].count = 0;
}

double Obstacles::meet(const Thing& t, const Vec3& from, const Vec3& d) {
    constexpr double never = 1e300;
    if (t.radius <= 0) {   // Möller and Trumbore
        const Vec3 e = t.b - t.a, f = t.c - t.a, p = cross(d, f);
        const double det = dot(e, p);
        if (std::fabs(det) < 1e-14) return never;
        const Vec3 s = from - t.a, q = cross(s, e);
        const double u = dot(s, p) / det, v = dot(d, q) / det, w = dot(f, q) / det;
        return u >= 0 && v >= 0 && u + v <= 1 && w > 0 ? w : never;
    }
    if (!t.is_bar) {
        const Vec3 c = t.a - from;
        const double b = dot(c, d), h = t.radius * t.radius - length2(c - d * b);
        if (h < 0) return never;
        const double root = std::sqrt(h);
        return b - root > 0 ? b - root : (b + root > 0 ? 0 : never);   // from inside: at once
    }
    const Vec3 axis = t.b - t.a, oc = from - t.a;
    const double aa = length2(axis), ad = dot(axis, d), ao = dot(axis, oc), r2 = t.radius * t.radius;
    const double k0 = aa * length2(oc) - ao * ao - r2 * aa;
    if (k0 < 0 && ao > 0 && ao < aa) return 0;
    const double k2 = aa - ad * ad, k1 = aa * dot(oc, d) - ao * ad;
    double h = k1 * k1 - k2 * k0;
    if (h < 0) return never;
    h = std::sqrt(h);
    const double w = (-k1 - h) / std::max(k2, 1e-12), y = ao + w * ad;
    if (y > 0 && y < aa) return w > 0 ? w : never;
    const double e = ((y < 0 ? 0 : aa) - ao) / ad;
    return std::fabs(k1 + k2 * e) < h && e > 0 ? e : never;
}

double Obstacles::way(const Vec3& from, const Vec3& direction, double reach, int body, bool any) const {
    if (nodes_.empty()) return reach;
    const float o[3] = {static_cast<float>(from.x), static_cast<float>(from.y), static_cast<float>(from.z)};
    float inverse[3];
    for (int k = 0; k < 3; ++k) inverse[k] = static_cast<float>(1 / (std::fabs(direction[k]) > 1e-12 ? direction[k] : 1e-12));
    std::uint32_t stack[64];
    int height = 0;
    stack[height++] = 0;
    while (height > 0) {
        const Node& n = nodes_[stack[--height]];
        float in = 0, out = static_cast<float>(reach);
        for (int k = 0; k < 3; ++k) {
            const float a = (n.lo[k] - o[k]) * inverse[k], b = (n.hi[k] - o[k]) * inverse[k];
            in = std::max(in, std::min(a, b));
            out = std::min(out, std::max(a, b));
        }
        if (in > out * 1.000002f) continue;
        if (n.count == 0) {
            if (height < 62) {
                stack[height++] = n.first;
                stack[height++] = n.first + 1;
            }
            continue;
        }
        for (std::uint32_t k = n.first; k < n.first + n.count; ++k) {
            const Thing& t = things_[k];
            if (t.body >= 0 && t.body == body) continue;
            const double w = meet(t, from, direction);
            if (w < reach) {
                reach = w;
                if (any) return reach;
            }
        }
    }
    return reach;
}

}  // namespace psiview
