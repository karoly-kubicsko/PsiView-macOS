// Pictures made by the core: lines of sight, ray-traced pictures, drawings, and the files they are written to.
#include <zlib.h>

#include <algorithm>
#include <clocale>
#include <cstring>
#include <random>

#include "check.h"
#include "psiview/analysis.h"
#include "psiview/export.h"
#include "psiview/font.h"
#include "psiview/ray.h"
#include "psiview/readers.h"
#include "psiview/text.h"
#include "psiview/trace.h"
#include "psiview/vector.h"
#include "psiview/writers.h"
#include "../src/strokes.h"

using namespace psiview;

namespace {

std::shared_ptr<const Document> open(const char* name) { return std::make_shared<Document>(read_file(std::string(EXAMPLES) + name)); }
std::shared_ptr<const Document> atoms(const char* xyz) { return std::make_shared<Document>(read_text(xyz, "test.xyz")); }

Viewer viewer(const std::shared_ptr<const Document>& d, const std::function<void(Style&)>& change = [](Style&) {}, double width = 480, double height = 360) {
    Viewer v;
    Style s;
    change(s);
    v.set_style(s);
    v.set_viewport({width, height});
    v.set_document(d);
    return v;
}

void show(Viewer& v, const FieldChoice& c, int points = 60000, const FieldChoice* paint = nullptr) {
    const SampledField f(v.document(), c);
    SurfaceOptions o;
    o.level = f.default_level();
    o.max_points = points;
    auto s = std::make_shared<Surface>(compute_surface(*f.field, f.survey, o));
    if (paint) paint_mesh(s->positive, *make_field(*v.document(), *paint));
    v.set_surface(s, paint ? 0.05 : 0);
    v.reset_view(false);
}

struct Pixel {
    int r, g, b, a;
};
Pixel at(const Image& im, int x, int y) {
    const std::uint8_t* p = &im.rgba[4 * (static_cast<std::size_t>(y) * static_cast<std::size_t>(im.width) + static_cast<std::size_t>(x))];
    return {p[0], p[1], p[2], p[3]};
}

// The mean difference of two pictures on white paper, and the share of pixels that differ clearly
std::pair<double, double> difference(const Image& a, const Image& b) {
    double sum = 0, far = 0;
    const std::size_t n = a.rgba.size() / 4;
    for (std::size_t k = 0; k < n; ++k) {
        double most = 0;
        for (std::size_t c = 0; c < 3; ++c) {
            const auto on_white = [&](const Image& im) { return im.rgba[4 * k + c] * (im.rgba[4 * k + 3] / 255.0) + 255 - im.rgba[4 * k + 3]; };
            most = std::max(most, std::fabs(on_white(a) - on_white(b)));
        }
        sum += most;
        far += most > 40;
    }
    return {sum / static_cast<double>(n), far / static_cast<double>(n)};
}

std::string inflated(const std::string& data) {
    std::string out(1 << 22, '\0');
    uLongf size = out.size();
    while (uncompress(reinterpret_cast<Bytef*>(out.data()), &size, reinterpret_cast<const Bytef*>(data.data()), static_cast<uLong>(data.size())) == Z_BUF_ERROR) {
        out.resize(2 * out.size());
        size = out.size();
    }
    out.resize(size);
    return out;
}

std::size_t count(const std::string& s, const std::string& part) {
    std::size_t n = 0;
    for (std::size_t p = s.find(part); p != std::string::npos; p = s.find(part, p + part.size())) ++n;
    return n;
}

// Whether every element of an XML text is closed in the right order, and nothing is written that is not a number
bool is_well_formed(const std::string& s) {
    std::vector<std::string> open;
    for (std::size_t p = s.find('<'); p != std::string::npos; p = s.find('<', p + 1)) {
        const std::size_t end = s.find('>', p);
        if (end == std::string::npos) return false;
        if (s[p + 1] == '?') continue;
        const bool closes = s[p + 1] == '/', alone = s[end - 1] == '/';
        const std::size_t from = p + (closes ? 2 : 1), stop = s.find_first_of(" />", from);
        const std::string name = s.substr(from, stop - from);
        if (closes) {
            if (open.empty() || open.back() != name) return false;
            open.pop_back();
        } else if (!alone) {
            open.push_back(name);
        }
        if (std::count(s.begin() + static_cast<std::ptrdiff_t>(p), s.begin() + static_cast<std::ptrdiff_t>(end), '"') % 2) return false;
    }
    return open.empty() && s.find("nan") == std::string::npos && s.find("inf") == std::string::npos;
}

}  // namespace

TEST(an_atom_on_a_line_of_sight) {
    for (const bool perspective : {true, false}) {
        const Viewer v = viewer(atoms("1\n\nO 0 0 0\n"), [&](Style& s) { s.perspective = perspective; s.representation = Representation::spheres; });
        const Scene s = freeze(v, 4.0 / 3, false);
        const Tracer t(s, Tracer::Purpose::picture);
        const double r = static_cast<double>(s.spheres[0].radius);
        const Hit h = t.solid(240, 180);
        CHECK_EQ(h.part, 0);
        CHECK_NEAR(h.depth, s.camera.state.distance - r, 1e-9);
        CHECK_NEAR(length(h.normal - Vec3{0, 0, 1}), 0, 1e-6);
        // as wide as geometry says
        const double d = s.camera.state.distance, tangent = perspective ? r / std::sqrt(d * d - r * r) : r / d;
        const double wide = tangent / std::tan(Camera::kFieldOfView / 2) * 180;
        CHECK(t.solid(240 + wide - 0.001, 180).part == 0 && t.solid(240 + wide + 0.001, 180).part == -1);
        CHECK(t.solid(240, 180 - wide + 0.001).part == 0 && t.solid(240, 180 - wide - 0.001).part == -1);
    }
}

TEST(lines_of_sight_go_in_and_out) {
    // through a closed surface as often in as out, also exactly along an axis and through the middle
    Viewer v = viewer(open("benzene.out"));
    show(v, {FieldKind::orbital, 0, 20});
    std::mt19937 random(3);
    std::uniform_real_distribution<double> x(0, 480), y(0, 360);
    for (const int axis : {-1, 0, 1, 2}) {
        if (axis >= 0) {
            v.look_along(axis);
            v.camera().finish();
        }
        const Scene s = freeze(v, 4.0 / 3, true);
        const Tracer t(s, Tracer::Purpose::drawing);
        Sight sight;
        int odd = 0, met = 0, unsorted = 0;
        for (int k = 0; k < 20000; ++k) {
            if (k == 0) t.look(240, 180, sight);
            else t.look(x(random), y(random), sight);
            odd += sight.veils.size() % 2 != 0;
            met += !sight.veils.empty();
            for (std::size_t i = 1; i < sight.veils.size(); ++i) unsorted += sight.veils[i].depth < sight.veils[i - 1].depth;
        }
        CHECK_EQ(odd, 0);
        CHECK_EQ(unsorted, 0);
        CHECK(met > 1500);
    }
}

TEST(obstacles) {
    const Scene s = freeze(viewer(atoms("2\n\nC 0 0 0\nO 1.2 0 0\n"), [](Style& q) { q.multiple_bonds = false; }), 1, false);
    const Obstacles o(s);
    const Vec3 c = s.camera.to_camera({}), u = normalized(s.camera.to_camera(open("water.out")->positions[0] * 0 + Vec3{2.267671, 0, 0}) - c);
    // from between the atoms, inside the bond: closed at once; from outside of it towards the middle of the first atom
    CHECK_NEAR(o.way(c + u * 1.1, u, 10, -1, false), 0, 1e-9);
    const Vec3 across = perpendicular(u);
    CHECK_NEAR(o.way(c + across * 5, -across, 100, -1, false), 5 - static_cast<double>(s.spheres[0].radius), 1e-6);
    CHECK_EQ(o.way(c + across * 5, across, 100, -1, false), 100.0);
    CHECK_EQ(o.way(c + across * 5, -across, 2, -1, false), 2.0);
    // many things: the same as trying them one after the other
    Viewer v = viewer(open("caffeine.out"));
    const Scene big = freeze(v, 1, false);
    const Obstacles all(big);
    std::mt19937 random(5);
    std::uniform_real_distribution<double> d(-1, 1);
    const Vec3 middle = big.camera.to_camera(big.camera.state.target);
    for (int k = 0; k < 2000; ++k) {
        const Vec3 from = middle + Vec3{d(random), d(random), d(random)} * 15, to = normalized({d(random), d(random), d(random)});
        double nearest = 1e4;
        for (const pv_sphere& p : big.spheres) {
            const Vec3 q = big.camera.to_camera({static_cast<double>(p.centre[0]), static_cast<double>(p.centre[1]), static_cast<double>(p.centre[2])}) - from;
            const double r = static_cast<double>(p.radius), b = dot(q, to), h = r * r - length2(q - to * b);
            if (h >= 0 && b + std::sqrt(h) > 0) nearest = std::min(nearest, std::max(0.0, b - std::sqrt(h)));
        }
        const double way = all.way(from, to, 1e4, -1, false);   // bars may be nearer
        CHECK(way <= nearest + 1e-6);
        CHECK((all.way(from, to, 1e4, -1, true) < 1e4) == (way < 1e4));
    }
}

TEST(ray_traced_pictures) {
    Viewer v = viewer(open("water.out"), [](Style& s) { s.background = Background::white; });
    const Image clear = trace_picture(freeze(v, 4.0 / 3, true), 160, 120, nullptr, 16);
    CHECK_EQ(at(clear, 1, 1).a, 0);
    CHECK_EQ(at(clear, 158, 118).a, 0);
    double x = 0, y = 0;
    v.camera().project(v.positions()[0], v.viewport(), x, y);
    const Pixel oxygen = at(clear, static_cast<int>(x / 3), static_cast<int>(y / 3));
    CHECK(oxygen.a == 255 && oxygen.r > 2 * oxygen.g && oxygen.r > 2 * oxygen.b);
    const Image full = trace_picture(freeze(v, 4.0 / 3, false), 160, 120, nullptr, 16);
    CHECK_EQ(at(full, 1, 1).a, 255);
    CHECK_EQ(at(full, 1, 1).r, 255);
    int black = 0;
    for (std::size_t k = 0; k < full.rgba.size(); k += 4) black += full.rgba[k] + full.rgba[k + 1] + full.rgba[k + 2] == 0;
    CHECK_EQ(black, 0);
    // where two atoms come close there is less light
    v = viewer(open("caffeine.out"), [](Style& s) { s.representation = Representation::spheres; s.depth_cue = false; });
    const auto light = [&](bool shadows) {
        Style s = v.style();
        s.occlusion = shadows;
        v.set_style(s);
        const Image im = trace_picture(freeze(v, 1, true), 120, 120, nullptr, 16);
        double sum = 0;
        for (std::size_t k = 0; k < im.rgba.size(); k += 4) sum += im.rgba[k] * im.rgba[k + 3];
        return sum;
    };
    const double without = light(false), with = light(true);
    std::printf("  light with shadows %.3f of that without\n", with / without);
    CHECK(with < 0.99 * without && with > 0.6 * without);
}

TEST(a_drawing_is_like_the_picture) {
    // every style, drawn with areas and lines, painted by a rasteriser that knows nothing of the scene, against the lines of sight
    struct Case {
        const char* name;
        const char* file;
        std::optional<FieldChoice> field;
        std::function<void(Style&)> style;
        bool transparent;
        double mean, far;       // the most that is allowed
    };
    const std::vector<Case> cases = {
        {"glass", "benzene.out", FieldChoice{FieldKind::orbital, 0, 20}, [](Style&) {}, true, 1.5, 0.007},
        {"glass on a background", "ethylene.out", FieldChoice{FieldKind::orbital, 0, 7}, [](Style& s) { s.background = Background::studio; }, false, 1.8, 0.004},
        {"solid", "formaldehyde.out", FieldChoice{FieldKind::orbital, 0, 8}, [](Style& s) { s.surface = SurfaceLook::solid; }, false, 1.8, 0.008},
        {"spheres", "caffeine.out", std::nullopt, [](Style& s) { s.representation = Representation::spheres; s.perspective = false; }, true, 1.5, 0.005},
        {"sticks", "caffeine.out", std::nullopt, [](Style& s) { s.representation = Representation::sticks; s.dark = true; }, false, 1.8, 0.005},
        {"lines", "caffeine.out", std::nullopt, [](Style& s) { s.representation = Representation::lines; s.background = Background::white; }, false, 1.5, 0.012},
        {"outlines", "water.out", std::nullopt, [](Style& s) { s.outlines = true; }, true, 1.8, 0.02},
        {"mesh", "water.out", FieldChoice{FieldKind::orbital, 0, 4}, [](Style& s) { s.surface = SurfaceLook::mesh; }, false, 7, 0.06}};
    for (const Case& c : cases) {
        Viewer v = viewer(open(c.file), [&](Style& s) { c.style(s); s.occlusion = false; });
        if (c.field) show(v, *c.field);
        const Scene s = freeze(v, 4.0 / 3, c.transparent);
        const Drawing d = draw_scene(s, nullptr, 5e5);
        const auto [mean, far] = difference(paint(d, 480, 360), trace_picture(s, 480, 360, nullptr, 16));
        std::printf("  %-22s mean %.2f, clearly different %.2f %%, %zu shapes\n", c.name, mean, 100 * far, d.shapes.size());
        CHECK(mean < c.mean);
        CHECK(far < c.far);
        CHECK_EQ(d.masks.size(), c.transparent && c.field ? 1u : 0u);
    }
}

TEST(a_drawing_has_no_gaps) {
    // solid things are opaque in every pixel inside them, also in a small picture: nothing shines through between two areas
    Viewer v = viewer(open("caffeine.out"), [](Style& s) { s.representation = Representation::spheres; });
    const Scene s = freeze(v, 4.0 / 3, true);
    const Tracer t(s, Tracer::Purpose::drawing);
    const Drawing d = draw_scene(s);   // on the usual grid
    for (const int width : {300, 480, 1100}) {
        const int height = width * 3 / 4;
        const double step = s.view.width / width;
        const Image im = paint(d, width, height);
        int gaps = 0, inside = 0;
        for (int y = 2; y < height - 2; ++y)
            for (int x = 2; x < width - 2; ++x) {
                bool all = true;
                for (const double q : {-0.6, 1.6})
                    for (const double p : {-0.6, 1.6}) all = all && t.solid((x + p) * step, (y + q) * step).part >= 0;
                if (!all) continue;
                ++inside;
                gaps += at(im, x, y).a < 252;
            }
        std::printf("  %d pixels wide: %d of %d not opaque\n", width, gaps, inside);
        CHECK(inside > width * height / 10);
        CHECK(gaps <= inside / 5000);
    }
}

TEST(the_slice_in_a_drawing) {
    Viewer v = viewer(open("formaldehyde.out"), [](Style& s) { s.occlusion = false; });
    const SampledField f(v.document(), {FieldKind::orbital, 0, 7});
    SliceStyle style;
    v.set_slice(std::make_shared<Slice>(compute_slice(*f.field, v.slice_plane(0, 0), 300)), style);
    v.face_slice();
    v.camera().finish();
    const Scene s = freeze(v, 1, true);
    const Drawing d = draw_scene(s, nullptr, 5e5);
    const auto lines = std::count_if(d.shapes.begin(), d.shapes.end(), [](const Shape& q) { return q.kind == Shape::Kind::line; });
    const auto dashed = std::count_if(d.shapes.begin(), d.shapes.end(), [](const Shape& q) { return !q.dashes.empty(); });
    CHECK(lines > 10);
    CHECK(dashed > 0);
    const auto [mean, far] = difference(paint(d, 360, 360), trace_picture(s, 360, 360, nullptr, 16));
    CHECK(mean < 6);
    CHECK(far < 0.05);
    CHECK_EQ(join({{0, 1}, {2, 1}, {3, 4}, {4, 5}, {5, 3}}, 6).size(), 2u);   // an open line and a closed one
}

TEST(names_in_a_drawing) {
    Viewer v = viewer(open("water.out"), [](Style& s) { s.labels = LabelKind::numbered; s.axes = true; });
    v.select({1, 2});   // not bonded: the dashes are to be seen
    const Drawing d = draw_scene(freeze(v, 4.0 / 3, false), nullptr, 3e5);
    std::vector<std::string> groups, texts;
    for (const Shape& s : d.shapes) {
        if (s.kind == Shape::Kind::group) groups.push_back(s.text);
        if (s.kind == Shape::Kind::text) texts.push_back(s.text + s.below);
    }
    for (const char* name : {"atom-O1", "atom-H2", "atom-H3", "bond-O1-H2", "bond-O1-H3", "measurement", "labels", "surface"}) CHECK_EQ(std::count(groups.begin(), groups.end(), name), 1);
    for (const char* text : {"O1", "H2", "H3", "x", "y", "z"}) CHECK_EQ(std::count(texts.begin(), texts.end(), text), 1);
    CHECK(std::any_of(texts.begin(), texts.end(), [](const std::string& s) { return s.find("1.5") == 0 && ends_with(s, " Å"); }));
}

TEST(curves) {
    // a circle needs few of them, and they stay close to it
    std::vector<Point> p;
    for (int k = 0; k < 400; ++k) p.push_back({100 * std::cos(2 * kPi * k / 400), 100 * std::sin(2 * kPi * k / 400)});
    Path path;
    path.move(p[0]);
    fit_curves(p, 0.02, true, path);
    CHECK(path.steps.size() <= 17);
    const Image im = [&] {
        Drawing d;
        d.width = d.height = 220;
        Shape s;
        s.path = path;
        for (Point& q : s.path.points) q = q + Point{110, 110};
        s.path.close();
        d.shapes.push_back(s);
        return paint(d, 220, 220);
    }();
    double area = 0;
    for (std::size_t k = 3; k < im.rgba.size(); k += 4) area += im.rgba[k] / 255.0;
    CHECK_NEAR(area, kPi * 10000, 20);
    path = {};
    path.move({0, 0});
    fit_curves({{0, 0}, {1, 0.001}, {2, 0}, {3, 0}}, 0.05, false, path);
    CHECK_EQ(path.steps, "ML");
}

TEST(letters) {
    const Font& f = Font::labels();
    CHECK_EQ(f.glyphs(), 105);
    CHECK_EQ(f.file().size() % 4, 0u);
    CHECK_EQ(f.glyph('A'), 'A' - ' ' + 1);
    CHECK_EQ(f.character(f.glyph(0x2212)), 0x2212u);
    CHECK_EQ(f.glyph(0x4E2D), 0);
    CHECK_NEAR(f.width("88"), 2 * f.width("8"), 1e-12);
    CHECK(f.width("i") < f.width("m") && f.width("m") < 1.2);
    CHECK(f.ascent() > 0.9 && f.descent() > 0.2);
    CHECK_EQ(characters_of("−1 Å").size(), 4u);
    // an I is an upright bar, as high as capital letters are
    Path p;
    f.write("I", {10, 50}, 40, p);
    double low = 1e9, high = -1e9;
    for (const Point& q : p.points) low = std::min(low, q.y), high = std::max(high, q.y);
    CHECK_NEAR(high, 50, 0.1);
    CHECK_NEAR(low, 50 - 0.727 * 40, 0.3);
    // an O has a hole
    Drawing d;
    d.width = d.height = 100;
    Shape s;
    s.kind = Shape::Kind::text;
    s.text = "O";
    s.size = 100;
    s.at = {50, 86};
    d.shapes.push_back(s);
    const Image im = paint(d, 100, 100);
    CHECK_EQ(at(im, 50, 50).a, 0);
    CHECK_EQ(at(im, 18, 50).a, 255);
}

TEST(png_files) {
    Image im;
    im.width = 37;
    im.height = 23;
    std::mt19937 random(1);
    for (int k = 0; k < 37 * 23 * 4; ++k) im.rgba.push_back(static_cast<std::uint8_t>(k % 4 == 3 ? 255 : random() % 7 * 30 + static_cast<unsigned>(k) / 40));
    for (const bool opaque : {true, false}) {
        if (!opaque) im.rgba[3] = 7;
        const std::string png = write_png(im, 300);
        CHECK_EQ(png.compare(0, 8, "\x89PNG\r\n\x1a\n"), 0);
        std::string data;
        std::vector<std::string> names;
        const auto number = [&](std::size_t p) { return static_cast<std::uint32_t>(static_cast<unsigned char>(png[p])) << 24 | static_cast<std::uint32_t>(static_cast<unsigned char>(png[p + 1])) << 16 | static_cast<std::uint32_t>(static_cast<unsigned char>(png[p + 2])) << 8 | static_cast<unsigned char>(png[p + 3]); };
        for (std::size_t p = 8; p < png.size();) {
            const std::size_t n = number(p);
            names.push_back(png.substr(p + 4, 4));
            if (names.back() == "IDAT") data += png.substr(p + 8, n);
            if (names.back() == "pHYs") CHECK_EQ(number(p + 8), 11811u);
            CHECK_EQ(number(p + 8 + n), static_cast<std::uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(&png[p + 4]), static_cast<uInt>(n + 4))));
            p += n + 12;
        }
        CHECK(names.front() == "IHDR" && names.back() == "IEND");
        CHECK_EQ(static_cast<int>(png[25]), opaque ? 2 : 6);
        // the pixels come back
        const std::size_t n = opaque ? 3 : 4, row = n * 37;
        const std::string raw = inflated(data);
        CHECK_EQ(raw.size(), (row + 1) * 23);
        std::vector<int> before(row, 0), now(row);
        bool same = true;
        for (std::size_t y = 0; y < 23; ++y) {
            const int f = raw[y * (row + 1)];
            for (std::size_t k = 0; k < row; ++k) {
                const int a = k >= n ? now[k - n] : 0, b = before[k], c = k >= n ? before[k - n] : 0, p = a + b - c;
                const int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
                const int guess = f == 0 ? 0 : (f == 1 ? a : (f == 2 ? b : (f == 3 ? (a + b) / 2 : (pa <= pb && pa <= pc ? a : (pb <= pc ? b : c)))));
                now[k] = (static_cast<unsigned char>(raw[y * (row + 1) + 1 + k]) + guess) & 255;
                same = same && now[k] == im.rgba[4 * (y * 37 + k / n) + k % n];
            }
            std::swap(before, now);
        }
        CHECK(same);
    }
    CHECK_EQ(base64("Man"), "TWFu");
    CHECK_EQ(base64("Ma"), "TWE=");
    CHECK_EQ(base64("M"), "TQ==");
}

TEST(svg_files) {
    std::setlocale(LC_ALL, "hu_HU.UTF-8");   // a decimal comma must not get in
    Viewer v = viewer(open("water.out"), [](Style& s) { s.labels = LabelKind::numbered; });
    show(v, {FieldKind::orbital, 0, 4});
    v.select({0, 1});
    PictureOptions o;
    o.format = PictureFormat::svg;
    o.ray = false;
    o.nodes = 2e5;
    o.millimetres = 84;
    const std::string clear = export_picture(freeze(v, 4.0 / 3, true), o), full = export_picture(freeze(v, 4.0 / 3, false), o);
    std::setlocale(LC_ALL, "C");
    CHECK(is_well_formed(clear));
    CHECK(is_well_formed(full));
    CHECK(clear.find("width=\"84mm\" height=\"63mm\" viewBox=\"0 0 480 360\"") != std::string::npos);
    CHECK_EQ(count(clear, "<mask "), 1u);
    CHECK_EQ(count(clear, "mask=\"url(#opacity0)\">\n<g opacity=\"0.999\">"), 1u);   // for WebKit
    CHECK_EQ(count(clear, "id=\"background\""), 0u);
    // programs that know no masks show the picture with a background all the same
    CHECK_EQ(count(full, "<mask "), 0u);
    CHECK_EQ(count(full, "id=\"background\""), 1u);
    CHECK_EQ(count(full, "<image"), 0u);
    CHECK(full.find(">O<tspan") != std::string::npos);
    CHECK(full.find(" Å</text>") != std::string::npos);
    CHECK_EQ(count(full, "<g id=\"atom-O1\">"), 1u);
    o.ray = true;
    o.width = 80;
    o.height = 60;
    const std::string traced = export_picture(freeze(v, 4.0 / 3, true), o);
    CHECK(is_well_formed(traced));
    CHECK_EQ(count(traced, "data:image/png;base64,iVBORw0KGgo"), 1u);
    CHECK(traced.find(">O<tspan") != std::string::npos);
}

TEST(pdf_files) {
    Viewer v = viewer(open("water.out"), [](Style& s) { s.labels = LabelKind::elements; });
    show(v, {FieldKind::orbital, 0, 4});
    for (const bool ray : {false, true})
        for (const bool transparent : {false, true}) {
            PictureOptions o;
            o.format = PictureFormat::pdf;
            o.ray = ray;
            o.nodes = 2e5;
            o.millimetres = 84;
            o.width = 80;
            o.height = 60;
            const std::string pdf = export_picture(freeze(v, 4.0 / 3, transparent), o);
            CHECK_EQ(pdf.compare(0, 8, "%PDF-1.4"), 0);
            CHECK(ends_with(pdf, "%%EOF\n"));
            CHECK(pdf.find("/MediaBox [0 0 238.11 178.58]") != std::string::npos);
            // the table of contents points to the objects
            const std::size_t start = static_cast<std::size_t>(std::atol(pdf.c_str() + pdf.rfind("startxref") + 10));
            CHECK_EQ(pdf.compare(start, 7, "xref\n0 "), 0);
            const int objects = std::atoi(pdf.c_str() + start + 7);
            const std::size_t table = pdf.find('\n', start + 5) + 1;
            for (int k = 1; k < objects; ++k) {
                const std::size_t place = static_cast<std::size_t>(std::atol(pdf.c_str() + table + 20 * static_cast<std::size_t>(k)));
                CHECK_EQ(pdf.compare(place, std::to_string(k).size() + 6, std::to_string(k) + " 0 obj"), 0);
            }
            // every stream is as long as it says, and can be read
            std::string all;
            for (std::size_t p = pdf.find("/Length "); p != std::string::npos; p = pdf.find("/Length ", p + 8)) {
                const std::size_t n = static_cast<std::size_t>(std::atol(pdf.c_str() + p + 8)), from = pdf.find("stream\n", p) + 7;
                CHECK_EQ(pdf.compare(from + n, 10, "\nendstream"), 0);
                all += inflated(pdf.substr(from, n));
            }
            CHECK(all.find("nan") == std::string::npos);
            CHECK(all.find("BT /Letters ") != std::string::npos);
            CHECK(all.find(Font::labels().file()) != std::string::npos);
            CHECK(all.find("beginbfchar") != std::string::npos);
            CHECK_EQ(count(pdf, "/Subtype /Image"), ray ? (transparent ? 2u : 1u) : 0u);
            CHECK_EQ(count(pdf, "/S /Luminosity"), !ray && transparent ? 1u : 0u);
            CHECK_EQ(count(pdf, "/Subtype /Type3"), 0u);
        }
}

TEST(pictures_can_be_stopped) {
    Viewer v = viewer(open("water.out"));
    show(v, {FieldKind::orbital, 0, 4});
    const Scene s = freeze(v, 1, true);
    for (const bool ray : {true, false}) {
        PictureOptions o;
        o.format = PictureFormat::pdf;
        o.ray = ray;
        o.nodes = 1e5;
        o.width = o.height = 60;
        Task task;
        export_picture(s, o, &task);
        CHECK(static_cast<double>(task.progress) > 0.85 && static_cast<double>(task.progress) <= 1.0001);
        task.cancelled = true;
        bool stopped = false;
        try {
            export_picture(s, o, &task);
        } catch (const Cancelled&) {
            stopped = true;
        }
        CHECK(stopped);
    }
    PictureOptions o;
    o.width = 0;
    CHECK_THROWS(export_picture(s, o), std::invalid_argument, "pixels");
}

TEST(pictures_of_anything) {
    // nothing at all, one atom, atoms behind and around the camera, very wide and very high
    PictureOptions drawing, traced;
    drawing.format = PictureFormat::svg;
    drawing.ray = false;
    drawing.nodes = 1e5;
    traced.width = 40;
    traced.height = 30;
    Viewer empty;
    empty.set_viewport({300, 200});
    CHECK(is_well_formed(export_picture(freeze(empty, 1.5, true), drawing)));
    CHECK(is_well_formed(export_picture(freeze(empty, 1.5, false), drawing)));
    CHECK(!export_picture(freeze(empty, 1.5, true), traced).empty());
    Viewer v = viewer(open("caffeine.out"), [](Style& s) { s.labels = LabelKind::elements; });
    for (const double factor : {8.0, 3.0, 0.002}) {
        v.zoom(factor);
        for (const bool perspective : {true, false}) {
            Style s = v.style();
            s.perspective = perspective;
            v.set_style(s);
            CHECK(is_well_formed(export_picture(freeze(v, 1, true), drawing)));
            CHECK(!export_picture(freeze(v, 1, true), traced).empty());
        }
    }
    for (const double shape : {0.05, 20.0}) CHECK(is_well_formed(export_picture(freeze(viewer(open("water.out")), shape, false), drawing)));
}

TEST_MAIN
