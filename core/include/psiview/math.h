// Small vector types of the viewer. Positions are in bohr (double); what goes to the graphics card is float.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace psiview {

constexpr double kPi = 3.14159265358979323846;
constexpr double kBohrInAngstrom = 0.529177210903;  // CODATA 2018, as ΨLab 28.0
constexpr double kHartreeInEV = 27.211386245988;    // CODATA 2018

struct Vec3 {
    double x = 0, y = 0, z = 0;

    Vec3() = default;
    constexpr Vec3(double a, double b, double c) : x(a), y(b), z(c) {}

    double& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }
    double operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(double s) { x *= s; y *= s; z *= s; return *this; }
};

inline Vec3 operator+(Vec3 a, const Vec3& b) { return a += b; }
inline Vec3 operator-(Vec3 a, const Vec3& b) { return a -= b; }
inline Vec3 operator-(const Vec3& a) { return {-a.x, -a.y, -a.z}; }
inline Vec3 operator*(Vec3 a, double s) { return a *= s; }
inline Vec3 operator*(double s, Vec3 a) { return a *= s; }
inline Vec3 operator/(Vec3 a, double s) { return a *= 1.0 / s; }
inline double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double length2(const Vec3& a) { return dot(a, a); }
inline double length(const Vec3& a) { return std::sqrt(dot(a, a)); }
inline double distance(const Vec3& a, const Vec3& b) { return length(a - b); }
// The unit vector along a; `fallback` for a vector without a direction.
inline Vec3 normalized(const Vec3& a, const Vec3& fallback = {0, 0, 1}) {
    const double n = length(a);
    return n > 1e-300 && std::isfinite(n) ? a / n : fallback;
}
inline Vec3 lerp(const Vec3& a, const Vec3& b, double t) { return a + (b - a) * t; }
inline bool finite(const Vec3& a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
// A unit vector perpendicular to the unit vector n.
inline Vec3 perpendicular(const Vec3& n) {
    const Vec3 a = std::fabs(n.x) < 0.8 ? Vec3(1, 0, 0) : Vec3(0, 1, 0);
    return normalized(a - n * dot(a, n));
}
inline double clamp(double x, double lo, double hi) { return std::max(lo, std::min(hi, x)); }
inline double smoothstep(double t) { t = clamp(t, 0, 1); return t * t * (3 - 2 * t); }

// A rotation. Unit quaternion (w, x, y, z).
struct Quat {
    double w = 1, x = 0, y = 0, z = 0;

    static Quat axis_angle(const Vec3& axis, double angle) {
        const Vec3 u = psiview::normalized(axis);
        const double s = std::sin(angle / 2);
        return {std::cos(angle / 2), u.x * s, u.y * s, u.z * s};
    }
    // The rotation with the columns x, y, z (right-handed, orthonormal): takes the axes onto them.
    static Quat from_axes(const Vec3& ex, const Vec3& ey, const Vec3& ez) {
        const double m00 = ex.x, m10 = ex.y, m20 = ex.z, m01 = ey.x, m11 = ey.y, m21 = ey.z, m02 = ez.x, m12 = ez.y,
                     m22 = ez.z;
        const double trace = m00 + m11 + m22;
        Quat q;
        if (trace > 0) {
            const double s = 2 * std::sqrt(trace + 1);
            q = {s / 4, (m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s};
        } else if (m00 > m11 && m00 > m22) {
            const double s = 2 * std::sqrt(std::max(1 + m00 - m11 - m22, 1e-300));
            q = {(m21 - m12) / s, s / 4, (m01 + m10) / s, (m02 + m20) / s};
        } else if (m11 > m22) {
            const double s = 2 * std::sqrt(std::max(1 + m11 - m00 - m22, 1e-300));
            q = {(m02 - m20) / s, (m01 + m10) / s, s / 4, (m12 + m21) / s};
        } else {
            const double s = 2 * std::sqrt(std::max(1 + m22 - m00 - m11, 1e-300));
            q = {(m10 - m01) / s, (m02 + m20) / s, (m12 + m21) / s, s / 4};
        }
        return q.normalized();
    }
    Quat normalized() const {
        const double n = std::sqrt(w * w + x * x + y * y + z * z);
        return n > 1e-300 ? Quat{w / n, x / n, y / n, z / n} : Quat{};
    }
    Quat conjugate() const { return {w, -x, -y, -z}; }
    Vec3 rotate(const Vec3& v) const {
        const Vec3 u{x, y, z};
        const Vec3 t = 2.0 * cross(u, v);
        return v + w * t + cross(u, t);
    }
};

inline Quat operator*(const Quat& a, const Quat& b) {
    return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}

// Spherical interpolation along the shorter arc.
inline Quat slerp(const Quat& a, Quat b, double t) {
    double c = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (c < 0) {
        b = {-b.w, -b.x, -b.y, -b.z};
        c = -c;
    }
    double u = 1 - t, v = t;
    if (c < 0.9999) {
        const double angle = std::acos(std::min(1.0, c)), s = std::sin(angle);
        u = std::sin((1 - t) * angle) / s;
        v = std::sin(t * angle) / s;
    }
    return Quat{u * a.w + v * b.w, u * a.x + v * b.x, u * a.y + v * b.y, u * a.z + v * b.z}.normalized();
}

// 4 x 4 matrix, column-major floats, as OpenGL and Metal read it.
struct Mat4 {
    std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float& at(int row, int col) { return m[static_cast<std::size_t>(col * 4 + row)]; }
    float at(int row, int col) const { return m[static_cast<std::size_t>(col * 4 + row)]; }
};

inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 c;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += a.at(i, k) * b.at(k, j);
            c.at(i, j) = s;
        }
    return c;
}

// Eigenvalues (descending) and unit eigenvectors of a symmetric 3 x 3 matrix.
struct Eigen3 {
    std::array<double, 3> values{};
    std::array<Vec3, 3> vectors{};
};
Eigen3 symmetric_eigen(const std::array<std::array<double, 3>, 3>& a);

struct Box {
    Vec3 lo{1e300, 1e300, 1e300}, hi{-1e300, -1e300, -1e300};
    bool empty() const { return lo.x > hi.x; }
    void add(const Vec3& p) {
        for (int k = 0; k < 3; ++k) {
            lo[k] = std::min(lo[k], p[k]);
            hi[k] = std::max(hi[k], p[k]);
        }
    }
    void grow(double d) {
        lo -= Vec3{d, d, d};
        hi += Vec3{d, d, d};
    }
    Vec3 centre() const { return (lo + hi) * 0.5; }
    Vec3 size() const { return hi - lo; }
};

}  // namespace psiview
