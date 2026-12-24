// A drawing: areas, lines, letters and pictures, painted one after the other. The same for PDF, for SVG and for pixels.
#pragma once

#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "psiview/elements.h"
#include "psiview/slice.h"

namespace psiview {

struct Point {
    double x = 0, y = 0;                    // y runs down
};
inline Point operator+(const Point& a, const Point& b) { return {a.x + b.x, a.y + b.y}; }
inline Point operator-(const Point& a, const Point& b) { return {a.x - b.x, a.y - b.y}; }
inline Point operator*(const Point& a, double s) { return {a.x * s, a.y * s}; }
inline double dot(const Point& a, const Point& b) { return a.x * b.x + a.y * b.y; }
inline double cross(const Point& a, const Point& b) { return a.x * b.y - a.y * b.x; }
inline double length(const Point& a) { return std::sqrt(dot(a, a)); }

// Lines and Bézier curves. An area is what they go around (not zero times).
struct Path {
    std::string steps;                      // M: to a new place, L: a line, C: a cubic curve, Z: back to the start
    std::vector<Point> points;              // 1, 1, 3 and 0 for each of them
    void move(const Point& p) { steps += 'M', points.push_back(p); }
    void line(const Point& p) { steps += 'L', points.push_back(p); }
    void curve(const Point& a, const Point& b, const Point& p) { steps += 'C', points.insert(points.end(), {a, b, p}); }
    void close() { steps += 'Z'; }
    bool empty() const { return steps.empty(); }
    void add(const Path& p) { steps += p.steps, points.insert(points.end(), p.points.begin(), p.points.end()); }
};
Path circle(const Point& centre, double radius);
Path rounded_rectangle(double x, double y, double width, double height, double radius);

struct Shape {
    enum class Kind {
        area, line,                         // `path` in `colour`; a line with round ends, `width` wide
        text,                               // `text` with a smaller, lower `below` behind it, in the middle of `at` on its base line
        gradient,                           // over the whole page, `colours` from the top to the bottom
        picture,                            // over the whole page
        group, end                          // named `text`; with the opacity of a mask if `mask` >= 0
    };
    Kind kind = Kind::area;
    Path path;
    Colour colour;
    double opacity = 1;
    double width = 0;
    std::vector<double> dashes;
    std::string text, below;
    Colour below_colour;
    Point at;
    double size = 0;
    std::vector<Colour> colours;
    std::shared_ptr<const Image> image;
    int mask = -1;
};
// How much smaller and lower (in units of the size) the second part of a text is
constexpr double kBelowSize = 0.68, kBelowDrop = 0.17, kBelowGap = 0.04;

struct Drawing {
    double width = 0, height = 0;           // of the page, in points
    std::string title;
    std::vector<Shape> shapes;
    std::vector<std::vector<Shape>> masks;  // areas in grey: white is opaque, black and what is not painted is clear
};

struct Scene;
// The labels of a scene with their plates, and its axes
void add_overlay(Drawing& drawing, const Scene& scene);

// The drawing as pixels, blended as every viewer does it (in sRGB), not premultiplied; and over a finished picture.
Image paint(const Drawing& drawing, int width, int height);
void paint_over(Image& image, const Drawing& drawing);

}  // namespace psiview
