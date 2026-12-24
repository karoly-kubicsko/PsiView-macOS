#include "psiview/camera.h"

#include <cmath>

namespace psiview {

namespace {

double half_tangent() { return std::tan(Camera::kFieldOfView / 2); }

// The shift of the picture that puts the centre of the free area where the camera looks (in units of the
// normalised device coordinates).
void shift_of(const Viewport& v, double& x, double& y) {
    x = (v.left - v.right) / std::max(v.width, 1.0);
    y = (v.bottom - v.top) / std::max(v.height, 1.0);
}

}  // namespace

Viewport picture_view(const Viewport& v, double shape) {
    const double wide = v.free_width(), high = v.free_height(), more = 0.5 * (wide / shape - high);
    return shape * high >= wide ? Viewport{shape * high, high} : Viewport{wide, wide / shape, 0, more, 0, more};
}

double Camera::scale(const Viewport& v) const { return 2 * state.distance * half_tangent() / v.free_height(); }

Vec3 Camera::on_ball(double x, double y, const Viewport& v) const {
    // Holroyd's trackball: a sphere that goes over into a hyperboloid, without a seam at its rim
    const double cx = v.left + v.free_width() / 2, cy = v.top + v.free_height() / 2;
    const double radius = 0.42 * std::min(v.free_width(), v.free_height());
    const double px = (x - cx) / radius, py = (cy - y) / radius, d2 = px * px + py * py;
    return normalized({px, py, d2 < 0.5 ? std::sqrt(1 - d2) : 0.5 / std::sqrt(d2)});
}

void Camera::turn_about(const Vec3& axis, double angle) {
    travelling_ = false;
    state.rotation = (Quat::axis_angle(axis, angle) * state.rotation).normalized();
}

void Camera::turn(double x0, double y0, double x1, double y1, const Viewport& v) {
    const Vec3 a = on_ball(x0, y0, v), b = on_ball(x1, y1, v);
    const Vec3 c = cross(a, b);
    const double s = length(c), angle = 1.6 * std::atan2(s, dot(a, b));
    if (s < 1e-9) return;
    turn_about(c, angle);
    spin_speed_ = 0;
    last_axis_ = normalized(c);
    last_angle_ = angle;
}

void Camera::move(double dx, double dy, const Viewport& v) {
    travelling_ = false;
    const double f = scale(v);
    state.target += state.rotation.conjugate().rotate({-dx * f, dy * f, 0});
}

void Camera::zoom(double factor) {
    if (!(factor > 0) || !std::isfinite(factor)) return;
    travelling_ = false;
    state.distance = clamp(state.distance / factor, 0.5, 1e6);
}

void Camera::release(double dt) {
    // slow drags end where they end
    const double speed = dt > 1e-4 && dt < 0.06 ? last_angle_ / dt : 0;
    spin_axis_ = last_axis_;
    spin_speed_ = speed > 0.6 ? std::min(speed, 12.0) : 0;
    last_angle_ = 0;
}

void Camera::stop() {
    spin_speed_ = 0;
    travelling_ = false;
}

void Camera::go_to(const ViewState& goal, double seconds) {
    spin_speed_ = 0;
    if (seconds <= 0) {
        state = goal;
        travelling_ = false;
        return;
    }
    from_ = state;
    goal_ = goal;
    duration_ = seconds;
    begin_ = -1;
    travelling_ = true;
}

bool Camera::advance(double now) {
    const double dt = last_ < 0 ? 0 : clamp(now - last_, 0, 0.1);
    last_ = now;
    if (travelling_) {
        if (begin_ < 0) begin_ = now;
        const double t = smoothstep((now - begin_) / duration_);
        state.rotation = slerp(from_.rotation, goal_.rotation, t);
        state.target = lerp(from_.target, goal_.target, t);
        state.distance = std::exp((1 - t) * std::log(from_.distance) + t * std::log(goal_.distance));
        if (t >= 1) {
            state = goal_;
            travelling_ = false;
        }
        return true;
    }
    if (spin_speed_ > 0) {
        state.rotation = (Quat::axis_angle(spin_axis_, spin_speed_ * dt) * state.rotation).normalized();
        spin_speed_ *= std::exp(-dt / 0.35);
        if (spin_speed_ < 0.05) spin_speed_ = 0;
        return true;
    }
    return false;
}

ViewState Camera::fit(const std::vector<Vec3>& points, const std::vector<double>& radii, const Vec3& right, const Vec3& up,
                      const Vec3& toward, const Viewport& v) const {
    ViewState s;
    s.rotation = Quat::from_axes(right, up, toward).conjugate();
    if (points.empty()) return s;
    Box box;   // in camera axes
    std::vector<Vec3> q;
    for (std::size_t i = 0; i < points.size(); ++i) {
        q.push_back(s.rotation.rotate(points[i]));
        const double r = i < radii.size() ? radii[i] : 0;
        box.add(q.back() - Vec3{r, r, r});
        box.add(q.back() + Vec3{r, r, r});
    }
    const Vec3 c = box.centre();
    s.target = s.rotation.conjugate().rotate(c);
    const double ty = half_tangent(), tx = ty * v.free_width() / v.free_height();
    double d = 0;
    for (std::size_t i = 0; i < q.size(); ++i) {
        const Vec3 p = q[i] - c;
        const double r = i < radii.size() ? radii[i] : 0, depth = perspective ? p.z : 0;
        d = std::max(d, depth + (std::fabs(p.x) + r * std::sqrt(1 + tx * tx)) / tx);
        d = std::max(d, depth + (std::fabs(p.y) + r * std::sqrt(1 + ty * ty)) / ty);
    }
    s.distance = std::max(4.0, 1.12 * d);
    return s;
}

Mat4 Camera::view_matrix() const {
    Mat4 m;
    for (int c = 0; c < 3; ++c) {
        Vec3 e;
        e[c] = 1;
        const Vec3 r = state.rotation.rotate(e);
        for (int k = 0; k < 3; ++k) m.at(k, c) = static_cast<float>(r[k]);
    }
    const Vec3 t = to_camera({});
    for (int k = 0; k < 3; ++k) m.at(k, 3) = static_cast<float>(t[k]);
    return m;
}

Mat4 Camera::projection_matrix(const Viewport& v, double near, double far, bool zero_to_one, double jx, double jy, double pw, double ph) const {
    Mat4 m;
    m.m.fill(0);
    double sx, sy;
    shift_of(v, sx, sy);
    if (pw > 0 && ph > 0) {
        sx += 2 * jx / pw;
        sy += 2 * jy / ph;
    }
    // the field of view is that of the free part
    const double ty = half_tangent() * v.height / v.free_height(), tx = half_tangent() * v.width / v.free_height();
    if (perspective) {
        m.at(0, 0) = static_cast<float>(1 / tx);
        m.at(1, 1) = static_cast<float>(1 / ty);
        m.at(0, 2) = static_cast<float>(-sx);
        m.at(1, 2) = static_cast<float>(-sy);
        m.at(3, 2) = -1;
        if (zero_to_one) {
            m.at(2, 2) = static_cast<float>(far / (near - far));
            m.at(2, 3) = static_cast<float>(near * far / (near - far));
        } else {
            m.at(2, 2) = static_cast<float>((far + near) / (near - far));
            m.at(2, 3) = static_cast<float>(2 * near * far / (near - far));
        }
    } else {
        const double h = state.distance;
        m.at(0, 0) = static_cast<float>(1 / (tx * h));
        m.at(1, 1) = static_cast<float>(1 / (ty * h));
        m.at(0, 3) = static_cast<float>(sx);
        m.at(1, 3) = static_cast<float>(sy);
        m.at(3, 3) = 1;
        m.at(2, 2) = static_cast<float>((zero_to_one ? 1 : 2) / (near - far));
        m.at(2, 3) = static_cast<float>(zero_to_one ? near / (near - far) : (far + near) / (near - far));
    }
    return m;
}

bool Camera::project(const Vec3& world, const Viewport& v, double& x, double& y) const {
    const Vec3 p = to_camera(world);
    const double w = perspective ? -p.z : state.distance;
    if (perspective && p.z > -1e-6) return false;
    double sx, sy;
    shift_of(v, sx, sy);
    const double ty = half_tangent() * v.height / v.free_height(), tx = half_tangent() * v.width / v.free_height();
    x = (p.x / (tx * w) + sx + 1) / 2 * v.width;
    y = (1 - (p.y / (ty * w) + sy)) / 2 * v.height;
    return true;
}

Ray Camera::ray(double x, double y, const Viewport& v) const {
    double sx, sy;
    shift_of(v, sx, sy);
    const double ty = half_tangent() * v.height / v.free_height(), tx = half_tangent() * v.width / v.free_height();
    const double a = (2 * x / v.width - 1 - sx) * tx, b = (1 - 2 * y / v.height - sy) * ty;
    if (perspective) return {{0, 0, 0}, normalized({a, b, -1})};
    return {{a * state.distance, b * state.distance, 0}, {0, 0, -1}};
}

}  // namespace psiview
