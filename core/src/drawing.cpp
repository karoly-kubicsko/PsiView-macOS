#include "psiview/drawing.h"

#include <algorithm>
#include <cmath>

#include "psiview/font.h"
#include "psiview/scene.h"

namespace psiview {

namespace {

constexpr double kRound = 0.5522847498;   // the handles of a quarter of a circle

std::vector<std::vector<Point>> polygons(const Path& path, double scale) {
    std::vector<std::vector<Point>> out;
    std::size_t k = 0;
    for (const char step : path.steps) {
        if (step == 'M') out.push_back({path.points[k++] * scale});
        else if (step == 'L') out.back().push_back(path.points[k++] * scale);
        else if (step == 'C') {
            const Point a = out.back().back(), b = path.points[k] * scale, c = path.points[k + 1] * scale, d = path.points[k + 2] * scale;
            k += 3;
            // not farther than a thirtieth of a pixel from the curve
            const int n = std::max(1, std::min(200, static_cast<int>(std::ceil(std::sqrt(12 * (length(a - b * 2 + c) + length(b - c * 2 + d)))))));
            for (int i = 1; i <= n; ++i) {
                const double t = static_cast<double>(i) / n, s = 1 - t;
                out.back().push_back(a * (s * s * s) + b * (3 * s * s * t) + c * (3 * s * t * t) + d * (t * t * t));
            }
        } else {
            out.back().push_back(out.back().front());
        }
    }
    return out;
}

// How much of every pixel an area covers. For every line the area to its right is added up, exactly for each pixel it
// crosses; the sum along a row then says how often a pixel lies inside.
class Coverage {
public:
    Coverage(int width, int height) : width_(width), height_(height), sums_(static_cast<std::size_t>(width + 2) * static_cast<std::size_t>(height), 0.0f) {}

    void add(const std::vector<Point>& polygon) {
        for (std::size_t k = 1; k < polygon.size(); ++k) line(polygon[k - 1], polygon[k]);
        if (polygon.size() > 1) line(polygon.back(), polygon.front());
    }
    // Calls body(x, y, share) for every pixel that is covered, and forgets the area.
    template <class F>
    void use(F&& body) {
        for (int y = std::max(0, top_); y <= std::min(height_ - 1, bottom_); ++y) {
            float* row = &sums_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_ + 2)];
            double sum = 0;
            for (int x = 0; x < width_ + 2; ++x) {
                sum += static_cast<double>(row[x]);
                row[x] = 0;
                const double share = std::min(1.0, std::fabs(sum));
                if (x < width_ && share > 1e-4) body(x, y, share);
            }
        }
        top_ = height_;
        bottom_ = -1;
    }

private:
    void line(Point a, Point b) {
        if (a.y == b.y) return;
        const double sign = a.y < b.y ? 1 : -1;
        if (sign < 0) std::swap(a, b);
        if (b.y <= 0 || a.y >= height_) return;
        const double slope = (b.x - a.x) / (b.y - a.y);
        const int first = std::max(0, static_cast<int>(std::floor(a.y))), last = std::min(height_ - 1, static_cast<int>(std::ceil(b.y)) - 1);
        top_ = std::min(top_, first);
        bottom_ = std::max(bottom_, last);
        for (int y = first; y <= last; ++y) {
            const double y0 = std::max(a.y, static_cast<double>(y)), y1 = std::min(b.y, y + 1.0), high = y1 - y0;
            if (high <= 0) continue;
            double x0 = clamp(a.x + (y0 - a.y) * slope, 0, width_), x1 = clamp(a.x + (y1 - a.y) * slope, 0, width_);
            if (x0 > x1) std::swap(x0, x1);
            float* row = &sums_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_ + 2)];
            const int from = static_cast<int>(x0), to = static_cast<int>(x1);
            const double d = sign * high;
            if (from == to) {
                const double mean = 0.5 * (x0 + x1) - from;
                row[from] += static_cast<float>(d * (1 - mean));
                row[from + 1] += static_cast<float>(d * mean);
                continue;
            }
            // in every pixel it crosses: whole rows where the line has passed already, and from the line on where it is
            double passed = 0, left = 0;
            for (int x = from; x <= to; ++x) {
                const double l = std::max(x0, static_cast<double>(x)), r = std::min(x1, x + 1.0), part = (r - l) / (x1 - x0);
                const double area = d * (passed + part * (1 - (0.5 * (l + r) - x)));
                row[x] += static_cast<float>(area - left);
                left = area;
                passed += part;
            }
            row[to + 1] += static_cast<float>(d - left);
        }
    }

    int width_, height_, top_ = 1 << 30, bottom_ = -1;
    std::vector<float> sums_;
};

struct Pixel {
    float r = 0, g = 0, b = 0, a = 0;   // multiplied by a
};

// Every line as an area: a rectangle for each piece, and a disc where two meet
void widen(const Path& path, double width, const std::vector<double>& dashes, double scale, Coverage& cover) {
    const double r = 0.5 * width * scale;
    const auto disc = [&](const Point& c) {
        std::vector<Point> p;
        const int n = std::max(8, std::min(48, static_cast<int>(6 * std::sqrt(r))));
        for (int k = 0; k < n; ++k) p.push_back(c + Point{std::cos(2 * kPi * k / n), std::sin(2 * kPi * k / n)} * r);
        cover.add(p);
    };
    for (const std::vector<Point>& line : polygons(path, scale)) {
        double at = 0;
        for (std::size_t k = 1; k < line.size(); ++k) {
            const Point d = line[k] - line[k - 1];
            const double l = length(d);
            if (l < 1e-9) continue;
            const Point u = d * (1 / l), n = Point{-u.y, u.x} * r;
            double from = 0;
            while (from < l) {   // the pieces of a dashed line
                double to = l;
                bool on = true;
                if (!dashes.empty()) {
                    double period = 0, place = 0;
                    for (const double q : dashes) period += q * scale;
                    place = std::fmod(at + from, period);
                    std::size_t q = 0;
                    while (q + 1 < dashes.size() && place >= dashes[q] * scale) place -= dashes[q++] * scale;
                    on = q % 2 == 0;
                    to = std::min(l, from + std::max(dashes[q] * scale - place, 1e-6));
                }
                if (on) {
                    const Point a = line[k - 1] + u * from, b = line[k - 1] + u * to;
                    cover.add({a - n, b - n, b + n, a + n});
                    if (dashes.empty()) disc(a), disc(b);
                }
                from = to;
            }
            at += l;
        }
    }
}

class Canvas {
public:
    Canvas(const Drawing& d, int width, int height)
        : drawing_(d), width_(width), height_(height), scale_(width / d.width), cover_(width, height), pixels_(static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) {}

    void draw(const std::vector<Shape>& shapes) {
        struct Layer {
            std::vector<Pixel> below;
            int mask;
        };
        std::vector<Layer> layers;
        for (const Shape& s : shapes) {
            switch (s.kind) {
                case Shape::Kind::area:
                    for (const auto& p : polygons(s.path, scale_)) cover_.add(p);
                    fill(s.colour, s.opacity);
                    break;
                case Shape::Kind::line:
                    widen(s.path, s.width, s.dashes, scale_, cover_);
                    fill(s.colour, s.opacity);
                    break;
                case Shape::Kind::text: {
                    const Font& font = Font::labels();
                    const double first = font.width(s.text) * s.size, second = s.below.empty() ? 0 : (kBelowGap + font.width(s.below) * kBelowSize) * s.size;
                    const double x = s.at.x - 0.5 * (first + second);
                    Path letters, small;
                    font.write(s.text, {x, s.at.y}, s.size, letters);
                    for (const auto& p : polygons(letters, scale_)) cover_.add(p);
                    fill(s.colour, s.opacity);
                    if (s.below.empty()) break;
                    font.write(s.below, {x + first + kBelowGap * s.size, s.at.y + kBelowDrop * s.size}, kBelowSize * s.size, small);
                    for (const auto& p : polygons(small, scale_)) cover_.add(p);
                    fill(s.below_colour, s.opacity);
                    break;
                }
                case Shape::Kind::gradient:
                    for (int y = 0; y < height_; ++y) {
                        const std::size_t last = s.colours.size() - 1;   // 0: one colour everywhere
                        const double t = (y + 0.5) / height_ * static_cast<double>(last);
                        const std::size_t k = std::min(static_cast<std::size_t>(t), last);
                        const float f = static_cast<float>(t - static_cast<double>(k));
                        const Colour &a = s.colours[k], &b = s.colours[std::min(k + 1, last)];
                        for (int x = 0; x < width_; ++x) put(x, y, {a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f}, 1);
                    }
                    break;
                case Shape::Kind::picture:
                    for (int y = 0; y < height_; ++y)
                        for (int x = 0; x < width_; ++x) {
                            const std::size_t i = 4 * (static_cast<std::size_t>(y * s.image->height / height_) * static_cast<std::size_t>(s.image->width) + static_cast<std::size_t>(x * s.image->width / width_));
                            const std::uint8_t* q = &s.image->rgba[i];
                            put(x, y, {static_cast<float>(q[0]) / 255, static_cast<float>(q[1]) / 255, static_cast<float>(q[2]) / 255}, q[3] / 255.0);
                        }
                    break;
                case Shape::Kind::group:
                    layers.push_back({s.mask >= 0 ? pixels_ : std::vector<Pixel>{}, s.mask});
                    if (s.mask >= 0) std::fill(pixels_.begin(), pixels_.end(), Pixel{});
                    break;
                case Shape::Kind::end: {
                    Layer l = std::move(layers.back());
                    layers.pop_back();
                    if (l.mask < 0) break;
                    Canvas mask(drawing_, width_, height_);
                    mask.draw(drawing_.masks[static_cast<std::size_t>(l.mask)]);
                    for (std::size_t k = 0; k < pixels_.size(); ++k) {
                        const float m = mask.pixels_[k].r, keep = 1 - pixels_[k].a * m;   // grey: any of its colours
                        const Pixel p = pixels_[k], q = l.below[k];
                        pixels_[k] = {p.r * m + q.r * keep, p.g * m + q.g * keep, p.b * m + q.b * keep, p.a * m + q.a * keep};
                    }
                    break;
                }
            }
        }
    }

    Image image() const {
        Image im;
        im.width = width_;
        im.height = height_;
        im.rgba.resize(4 * pixels_.size());
        for (std::size_t k = 0; k < pixels_.size(); ++k) {
            const Pixel& p = pixels_[k];
            if (!(p.a > 0)) continue;
            const float c[4] = {p.r / p.a, p.g / p.a, p.b / p.a, p.a};
            for (std::size_t i = 0; i < 4; ++i) im.rgba[4 * k + i] = static_cast<std::uint8_t>(std::max(0.0f, std::min(1.0f, c[i])) * 255 + 0.5f);
        }
        return im;
    }
    void start_with(const Image& im) {
        for (std::size_t k = 0; k < pixels_.size(); ++k) {
            const float a = static_cast<float>(im.rgba[4 * k + 3]) / 255;
            pixels_[k] = {static_cast<float>(im.rgba[4 * k]) / 255 * a, static_cast<float>(im.rgba[4 * k + 1]) / 255 * a, static_cast<float>(im.rgba[4 * k + 2]) / 255 * a, a};
        }
    }

private:
    void put(int x, int y, const Colour& c, double opacity) {
        Pixel& p = pixels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)];
        const float a = static_cast<float>(opacity), keep = 1 - a;
        p = {c.r * a + p.r * keep, c.g * a + p.g * keep, c.b * a + p.b * keep, a + p.a * keep};
    }
    void fill(const Colour& c, double opacity) {
        cover_.use([&](int x, int y, double share) { put(x, y, c, share * opacity); });
    }

    const Drawing& drawing_;
    int width_, height_;
    double scale_;
    Coverage cover_;
    std::vector<Pixel> pixels_;
};

}  // namespace

Path circle(const Point& c, double r) { return rounded_rectangle(c.x - r, c.y - r, 2 * r, 2 * r, r); }

Path rounded_rectangle(double x, double y, double w, double h, double r) {
    r = std::min({r, 0.5 * w, 0.5 * h});
    const double k = r * (1 - kRound), right = x + w, bottom = y + h;
    Path p;
    p.move({x + r, y});
    if (w > 2 * r) p.line({right - r, y});
    p.curve({right - k, y}, {right, y + k}, {right, y + r});
    if (h > 2 * r) p.line({right, bottom - r});
    p.curve({right, bottom - k}, {right - k, bottom}, {right - r, bottom});
    if (w > 2 * r) p.line({x + r, bottom});
    p.curve({x + k, bottom}, {x, bottom - k}, {x, bottom - r});
    if (h > 2 * r) p.line({x, y + r});
    p.curve({x, y + k}, {x + k, y}, {x + r, y});
    p.close();
    return p;
}

Image paint(const Drawing& d, int width, int height) {
    Canvas c(d, width, height);
    c.draw(d.shapes);
    return c.image();
}

void paint_over(Image& im, const Drawing& d) {
    if (d.shapes.empty()) return;
    Canvas c(d, im.width, im.height);
    c.start_with(im);
    c.draw(d.shapes);
    im = c.image();
}

// The labels look as those of the renderers (text_atlas.cpp, TextAtlas.swift)
void add_overlay(Drawing& d, const Scene& scene) {
    if (scene.lines.empty() && scene.labels.empty()) return;
    Shape group;
    group.kind = Shape::Kind::group;
    group.text = "labels";
    d.shapes.push_back(group);
    for (const pv_line& l : scene.lines) {
        Shape s;
        s.kind = Shape::Kind::line;
        s.path.move({static_cast<double>(l.x0), static_cast<double>(l.y0)});
        s.path.line({static_cast<double>(l.x1), static_cast<double>(l.y1)});
        s.width = static_cast<double>(l.width);
        s.colour = {l.colour[0], l.colour[1], l.colour[2]};
        s.opacity = static_cast<double>(l.colour[3]);
        d.shapes.push_back(std::move(s));
    }
    const Font& font = Font::labels();
    const auto grey = [](double x) { return Colour{static_cast<float>(x), static_cast<float>(x), static_cast<float>(x)}; };
    for (const pv_label& l : scene.labels) {
        const bool dark = l.dark != 0, atom = l.kind == PV_LABEL_ATOM, plate = l.kind == PV_LABEL_PLATE;
        const double size = static_cast<double>(l.size), x = static_cast<double>(l.x), y = static_cast<double>(l.y);
        const Colour own{l.colour[0], l.colour[1], l.colour[2]};
        Shape t;
        t.kind = Shape::Kind::text;
        t.text = l.text;
        t.below = l.subscript;
        t.size = size;
        t.at = {x, y + 0.5 * (font.ascent() - font.descent()) * size};
        t.opacity = static_cast<double>(l.opacity);
        t.colour = atom || plate ? grey(dark ? 0.96 : 0.10) : own;
        t.below_colour = grey(dark ? 0.86 : 0.22);
        if (atom || plate) {
            const double content = (font.width(t.text) + (t.below.empty() ? 0 : kBelowGap + kBelowSize * font.width(t.below))) * size;
            const double rim = atom ? 1.5 : 0.8, height = (font.ascent() + font.descent()) * size + 3.6;
            double width = content + (atom ? 10 : 13);
            if (atom) width = std::max(width, height);   // a short one is a disc
            Shape s;
            s.path = rounded_rectangle(x - 0.5 * (width - rim), y - 0.5 * (height - rim), width - rim, height - rim, atom ? height : 0.32 * height);
            s.colour = dark ? Colour{0.10f, 0.10f, 0.12f} : grey(1);
            s.opacity = (dark ? 0.84 : 0.90) * t.opacity;
            d.shapes.push_back(s);
            // the rim in the colour of the atom; white hydrogen has a grey one
            s.kind = Shape::Kind::line;
            s.width = rim;
            const double light = 0.299 * static_cast<double>(own.r) + 0.587 * static_cast<double>(own.g) + 0.114 * static_cast<double>(own.b);
            s.colour = plate ? grey(dark ? 1 : 0) : (light > 0.85 ? grey(dark ? 0.55 : 0.63) : own);
            s.opacity = (plate ? 0.14 : 1) * t.opacity;
            d.shapes.push_back(std::move(s));
        }
        d.shapes.push_back(std::move(t));
    }
    group.kind = Shape::Kind::end;
    d.shapes.push_back(group);
}

}  // namespace psiview
