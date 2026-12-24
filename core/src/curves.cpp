// Curves through points, after P. J. Schneider: An algorithm for automatically fitting digitized curves (Graphics Gems, 1990)
#include <algorithm>
#include <cmath>

#include "psiview/vector.h"

namespace psiview {

namespace {

Point unit(const Point& a) {
    const double l = length(a);
    return l > 1e-12 ? a * (1 / l) : Point{};
}

struct Cubic {
    Point p[4];
    Point at(double t) const {
        const double s = 1 - t;
        return p[0] * (s * s * s) + p[1] * (3 * s * s * t) + p[2] * (3 * s * t * t) + p[3] * (t * t * t);
    }
};

class Fitter {
public:
    Fitter(const std::vector<Point>& points, double tolerance, Path& path) : p_(points), limit_(tolerance * tolerance), path_(path) {}

    // The points from `first` to `last`, with the directions at both ends (pointing inwards)
    void fit(std::size_t first, std::size_t last, const Point& start, const Point& end, int depth = 0) {
        const Point a = p_[first], b = p_[last];
        const double chord = length(b - a);
        if (is_straight(first, last)) {
            path_.line(b);
            return;
        }
        if (last - first == 1) {
            path_.curve(a + start * (chord / 3), b + end * (chord / 3), b);
            return;
        }
        std::vector<double> u{0};
        for (std::size_t k = first + 1; k <= last; ++k) u.push_back(u.back() + length(p_[k] - p_[k - 1]));
        const double whole = u.back();
        if (!(whole > 0)) return;
        for (double& x : u) x /= whole;
        std::size_t worst = (first + last) / 2;
        for (int round = 0; round < 5; ++round) {
            const Cubic c = through(first, last, u, start, end);
            const double miss = farthest(c, first, u, worst);
            if (miss < limit_) {
                path_.curve(c.p[1], c.p[2], c.p[3]);
                return;
            }
            if (miss > 16 * limit_) break;
            for (std::size_t k = 1; k + 1 < u.size(); ++k) u[k] = nearer(c, p_[first + k], u[k]);
        }
        if (depth > 60) {
            path_.line(b);
            return;
        }
        const Point middle = unit(p_[worst - 1] - p_[worst + 1]);
        fit(first, worst, start, middle, depth + 1);
        fit(worst, last, middle * -1, end, depth + 1);
    }

private:
    bool is_straight(std::size_t first, std::size_t last) const {
        const Point a = p_[first], u = unit(p_[last] - a);
        const double l = length(p_[last] - a);
        if (!(l > 0)) return false;   // once around
        for (std::size_t k = first + 1; k < last; ++k) {
            const Point d = p_[k] - a;
            const double along = dot(d, u), off = cross(u, d);
            if (off * off > 0.25 * limit_ || along < 0 || along > l) return false;
        }
        return true;
    }

    Cubic through(std::size_t first, std::size_t last, const std::vector<double>& u, const Point& start, const Point& end) const {
        const Point a = p_[first], b = p_[last];
        double c00 = 0, c01 = 0, c11 = 0, x0 = 0, x1 = 0;
        for (std::size_t k = 0; k < u.size(); ++k) {
            const double t = u[k], s = 1 - t, b0 = s * s * s, b1 = 3 * s * s * t, b2 = 3 * s * t * t, b3 = t * t * t;
            const Point q0 = start * b1, q1 = end * b2, d = p_[first + k] - a * (b0 + b1) - b * (b2 + b3);
            c00 += dot(q0, q0);
            c01 += dot(q0, q1);
            c11 += dot(q1, q1);
            x0 += dot(q0, d);
            x1 += dot(q1, d);
        }
        const double det = c00 * c11 - c01 * c01, chord = length(b - a);
        double l0 = std::fabs(det) > 1e-14 ? (x0 * c11 - x1 * c01) / det : 0, l1 = std::fabs(det) > 1e-14 ? (c00 * x1 - c01 * x0) / det : 0;
        // handles that point backwards or far away: those of a flat arc
        if (!(l0 > 1e-3 * chord) || !(l1 > 1e-3 * chord) || l0 > 3 * chord || l1 > 3 * chord) l0 = l1 = chord / 3;
        return {{a, a + start * l0, b + end * l1, b}};
    }

    double farthest(const Cubic& c, std::size_t first, const std::vector<double>& u, std::size_t& worst) const {
        double most = 0;
        worst = first + u.size() / 2;
        for (std::size_t k = 1; k + 1 < u.size(); ++k) {
            const Point d = c.at(u[k]) - p_[first + k];
            if (dot(d, d) > most) {
                most = dot(d, d);
                worst = first + k;
            }
        }
        return most;
    }

    // One step of Newton's method towards the foot of a point on the curve
    static double nearer(const Cubic& c, const Point& q, double t) {
        const double s = 1 - t;
        const Point d = c.at(t) - q;
        const Point first = ((c.p[1] - c.p[0]) * (s * s) + (c.p[2] - c.p[1]) * (2 * s * t) + (c.p[3] - c.p[2]) * (t * t)) * 3;
        const Point second = ((c.p[2] - c.p[1] * 2 + c.p[0]) * s + (c.p[3] - c.p[2] * 2 + c.p[1]) * t) * 6;
        const double slope = dot(first, first) + dot(d, second);
        return std::fabs(slope) < 1e-12 ? t : std::max(0.0, std::min(1.0, t - dot(d, first) / slope));
    }

    const std::vector<Point>& p_;
    const double limit_;
    Path& path_;
};

}  // namespace

void fit_curves(const std::vector<Point>& points, double tolerance, bool closed, Path& path) {
    if (points.size() < 2) return;
    std::vector<Point> p = points;
    if (closed) p.push_back(p.front());
    // the directions at the ends from a few points
    const std::size_t n = p.size(), reach = std::min<std::size_t>(2, n - 1);
    Point start = unit(p[reach] - p[0]), end = unit(p[n - 1 - reach] - p[n - 1]);
    if (closed) {
        start = unit(p[1] - p[n - 2]);
        end = start * -1;
    } else if (reach == 2) {   // that of the parabola through three points
        start = unit((p[1] - p[0]) * 2 - (p[2] - p[0]) * 0.5);
        end = unit((p[n - 2] - p[n - 1]) * 2 - (p[n - 3] - p[n - 1]) * 0.5);
    }
    Fitter(p, tolerance, path).fit(0, n - 1, start, end);
}

}  // namespace psiview
