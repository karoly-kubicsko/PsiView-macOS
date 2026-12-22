// Isosurfaces: closed, oriented, exact; what they enclose.
#include <map>
#include <set>

#include "check.h"
#include "psiview/analysis.h"
#include "psiview/readers.h"
#include "psiview/slice.h"
#include "psiview/surface.h"

using namespace psiview;

namespace {

// Every edge belongs to two triangles, which run along it in opposite directions.
bool closed(const Mesh& m) {
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> edges;
    for (std::size_t t = 0; t < m.triangles.size(); t += 3)
        for (std::size_t k = 0; k < 3; ++k)
            if (++edges[{m.triangles[t + k], m.triangles[t + (k + 1) % 3]}] > 1) return false;
    for (const auto& [e, n] : edges)
        if (!edges.count({e.second, e.first})) return false;
    return true;
}

int pieces(const Mesh& m) {
    std::vector<std::uint32_t> parent(m.vertex_count());
    for (std::uint32_t i = 0; i < parent.size(); ++i) parent[i] = i;
    const std::function<std::uint32_t(std::uint32_t)> root = [&](std::uint32_t i) { return parent[i] == i ? i : parent[i] = root(parent[i]); };
    for (std::size_t t = 0; t < m.triangles.size(); t += 3)
        for (std::size_t k = 1; k < 3; ++k) parent[root(m.triangles[t + k])] = root(m.triangles[t]);
    std::set<std::uint32_t> roots;
    for (std::uint32_t t : m.triangles) roots.insert(root(t));
    return static_cast<int>(roots.size());
}

Vec3 at(const std::vector<float>& v, std::size_t i) { return {v[3 * i], v[3 * i + 1], v[3 * i + 2]}; }

}  // namespace

TEST(every_configuration_closes) {
    // random values: every one of the 256 configurations of a cube, side by side in every combination
    std::uint32_t state = 12345;
    const auto random = [&] { return static_cast<float>((state = state * 1664525u + 1013904223u) >> 16) / 65536.0f - 0.5f; };
    Grid g = Grid::over({{0, 0, 0}, {24, 24, 24}}, 1);
    std::vector<float> f(g.size());
    for (int k = 0; k < g.n[2]; ++k)
        for (int j = 0; j < g.n[1]; ++j)
            for (int i = 0; i < g.n[0]; ++i) {
                const bool rim = i == 0 || j == 0 || k == 0 || i == g.n[0] - 1 || j == g.n[1] - 1 || k == g.n[2] - 1;
                f[g.index(i, j, k)] = rim ? -1.0f : random();
            }
    const Mesh m = marching_cubes(f, g, 0.05, 1);
    CHECK(m.triangle_count() > 10000);
    CHECK(closed(m));
    CHECK(mesh_volume(m) > 0);
    // with axes of the other handedness (cube files) the triangles still face outwards
    Grid mirrored = g;
    std::swap(mirrored.axes[0], mirrored.axes[2]);
    const Mesh n = marching_cubes(f, mirrored, 0.05, 1);
    CHECK(closed(n));
    CHECK_NEAR(mesh_volume(n), mesh_volume(m), 1e-2);
}

TEST(a_sphere) {
    const HydrogenicField f(1, 0, 0, 1);
    const Survey s(f);
    const double level = 0.05, r = -std::log(level * std::sqrt(kPi));
    const Surface x = compute_surface(f, s, {level, 300000, true});
    CHECK(x.negative.empty());
    CHECK(closed(x.positive));
    CHECK_EQ(pieces(x.positive), 1);
    CHECK_NEAR(mesh_volume(x.positive) / (4 * kPi / 3 * r * r * r), 1, 2e-3);
    CHECK_NEAR(mesh_area(x.positive) / (4 * kPi * r * r), 1, 2e-3);
    double worst = 0, tilt = 0;
    for (std::size_t i = 0; i < x.positive.vertex_count(); ++i) {
        const Vec3 p = at(x.positive.positions, i);
        worst = std::max(worst, std::fabs(length(p) - r));
        tilt = std::max(tilt, distance(at(x.positive.normals, i), normalized(p)));
    }
    CHECK_NEAR(worst, 0, 1e-5);
    CHECK_NEAR(tilt, 0, 1e-5);
    // what it encloses: 1 - exp(-2r)(1 + 2r + 2r²)
    CHECK_NEAR(s.enclosed(level), 1 - std::exp(-2 * r) * (1 + 2 * r + 2 * r * r), 0.01);
    CHECK_NEAR(s.enclosed(s.level_for(0.8)), 0.8, 0.005);
}

TEST(lobes_of_hydrogen_like_orbitals) {
    struct Case {
        int n, l, m, positive, negative;
    };
    // the lobes at the level that encloses 60 %: the nodes keep them apart
    for (const Case& c : {Case{2, 1, 0, 1, 1}, Case{3, 2, -2, 2, 2}, Case{3, 2, 0, 2, 1}, Case{4, 3, 2, 4, 4}, Case{3, 1, 1, 2, 2}}) {
        const HydrogenicField f(c.n, c.l, c.m, 1);
        const Survey s(f);
        const double level = c.n == 3 && c.l == 1 ? 0.004 : s.level_for(0.6);
        const Surface x = compute_surface(f, s, {level, 400000, true});
        CHECK(closed(x.positive) && closed(x.negative));
        CHECK_EQ(pieces(x.positive), c.positive);
        CHECK_EQ(pieces(x.negative), c.negative);
        double worst = 0;
        for (std::size_t i = 0; i < x.negative.vertex_count(); ++i) worst = std::max(worst, std::fabs(f.value(at(x.negative.positions, i)) / -level - 1));
        CHECK_NEAR(worst, 0, 5e-6);
    }
}

TEST(orbitals_of_a_molecule) {
    const auto d = std::make_shared<Document>(read_file(TEST_DATA "hof-ccpvtz.molden"));
    double sum = 0;
    for (int k : {0, 4, 8, 9, 10}) {
        const SampledField f(d, {FieldKind::orbital, 0, k});
        const double level = f.default_level();
        const Surface x = compute_surface(*f.field, f.survey, {level, 300000, true});
        CHECK(!x.positive.empty() || !x.negative.empty());
        CHECK(closed(x.positive) && closed(x.negative));
        CHECK(!x.cut);
        const double share = f.survey.enclosed(level);
        CHECK(share > 0.3 && share < 1);
        sum += share;
        // no vertex off the surface
        double worst = 0;
        for (const auto& [m, sign] : {std::pair{&x.positive, 1.0}, std::pair{&x.negative, -1.0}})
            for (std::size_t i = 0; i < m->vertex_count(); ++i) worst = std::max(worst, std::fabs(sign * f.field->value(at(m->positions, i)) / level - 1));
        CHECK_NEAR(worst, 0, 2e-2);
    }
    CHECK(sum > 2);
}

TEST(painted_density) {
    const auto d = std::make_shared<Document>(read_file(TEST_DATA "water-ccpvdz.molden"));
    const SampledField rho(d, {FieldKind::density, -1, 0});
    CHECK_NEAR(rho.default_level(), 0.002, 1e-12);
    CHECK(rho.survey.enclosed(0.002) > 0.97);
    Surface x = compute_surface(*rho.field, rho.survey, {0.002, 200000, true});
    CHECK(x.negative.empty());
    CHECK(closed(x.positive));
    paint_mesh(x.positive, *make_field(*d, {FieldKind::potential, -1, 0}));
    // the oxygen side is negative, the hydrogen side positive; the hydrogens lie at negative z
    double top = 0, bottom = 0;
    float highest = -100, lowest = 100;
    for (std::size_t i = 0; i < x.positive.vertex_count(); ++i) {
        const float z = x.positive.positions[3 * i + 2];
        if (z > highest) highest = z, top = x.positive.values[i];
        if (z < lowest) lowest = z, bottom = x.positive.values[i];
    }
    CHECK(top < -0.02);
    CHECK(bottom > 0.02);
    // most values are interpolated: close to the exact ones
    const std::vector<float> quick = x.positive.values;
    paint_mesh(x.positive, *make_field(*d, {FieldKind::potential, -1, 0}), nullptr, 0);
    double worst = 0, sum = 0;
    for (std::size_t i = 0; i < quick.size(); ++i) {
        const double e = std::fabs(static_cast<double>(quick[i]) - static_cast<double>(x.positive.values[i]));
        worst = std::max(worst, e);
        sum += e * e;
    }
    CHECK_NEAR(worst, 0, 1.25e-3);
    CHECK_NEAR(std::sqrt(sum / static_cast<double>(quick.size())), 0, 1.5e-4);
    CHECK(quick != x.positive.values);
    // the note names what is shown and what encloses it
    const std::string note = surface_note(rho, {FieldKind::potential, -1, 0}, 0.002, &x);
    CHECK(note.find("Electrostatic potential. The surface encloses 9") == 0 && note.find("% of the electrons.") != std::string::npos);
}

TEST(volumes_and_their_ends) {
    const auto d = std::make_shared<Document>(read_file(TEST_DATA "water-homo.cube"));
    const SampledField f(d, {FieldKind::volume, 0, 0});
    const Surface x = compute_surface(*f.field, f.survey, {0.05, 0, true});
    CHECK(closed(x.positive) && closed(x.negative) && !x.cut);
    // the same lobes as from the orbital itself
    const auto m = std::make_shared<Document>(read_file(TEST_DATA "water-ccpvdz.molden"));
    const SampledField e(m, {FieldKind::orbital, 0, 4});
    const Surface y = compute_surface(*e.field, e.survey, {0.05, 300000, true});
    CHECK_NEAR(mesh_volume(x.positive) / mesh_volume(y.positive), 1, 0.02);
    // a level that reaches the end of the grid is said to be cut
    const Surface z = compute_surface(*f.field, f.survey, {1e-6, 0, true});
    CHECK(z.cut);
    CHECK(surface_note(f, f.choice, 1e-6, &z).find("open where the volume in the file ends") != std::string::npos);
    CHECK_EQ(surface_note(e, e.choice, 1e3, nullptr).find("Orbital 5 (HOMO), ε = −0."), 0u);
    const Surface nothing;
    CHECK(surface_note(e, e.choice, 1e3, &nothing).find("Nothing reaches this isovalue") != std::string::npos);
}

TEST(nothing_to_show) {
    const HydrogenicField f(1, 0, 0, 1);
    const Survey s(f);
    const Surface x = compute_surface(f, s, {5, 100000, true});
    CHECK(x.positive.empty() && x.negative.empty());
    CHECK(compute_surface(f, s, {-1, 100000, true}).positive.empty());
    CHECK_EQ(s.enclosed(5), 0.0);
}

TEST(cancelling) {
    Task t;
    t.cancelled = true;
    const HydrogenicField f(4, 2, 1, 1);
    bool cancelled = false;
    try {
        const Survey s(f, &t);
    } catch (const Cancelled&) {
        cancelled = true;
    }
    CHECK(cancelled);
}

TEST(slices) {
    const HydrogenicField f(2, 1, 0, 1);
    SlicePlane p;
    p.centre = {0, 0, 0};
    p.right = {1, 0, 0};
    p.up = {0, 0, 1};
    p.half_width = 10;
    const Slice s = compute_slice(f, p, 201);
    CHECK_NEAR(s.values[0], f.value({-10, 0, 10}), 1e-7);          // the upper left corner
    CHECK_NEAR(s.values[200 * 201 + 200], f.value({10, 0, -10}), 1e-7);
    CHECK_NEAR(s.values[100 * 201 + 100], 0, 1e-9);
    CHECK_NEAR(s.largest, f.value({0, 0, 2}), 1e-3);
    const Image im = draw_slice(s, {});
    CHECK_EQ(im.rgba.size(), 201u * 201 * 4);
    // blue above, red below
    const auto px = [&](int x, int y) { return &im.rgba[static_cast<std::size_t>(4 * (y * 201 + x))]; };
    CHECK(px(103, 84)[2] > px(103, 84)[0]);
    CHECK(px(103, 116)[0] > px(103, 116)[2]);
    CHECK_EQ(slice_note(s, 0.05), "");
    CHECK(slice_note(s, 1).find("below the lowest") != std::string::npos);
    p.up = {0, 1, 0};   // the plane in which a 2p_z orbital is zero
    CHECK(slice_note(compute_slice(f, p, 51), 0.05).find("nodal plane") != std::string::npos);
}

TEST(a_slice_of_a_slow_field) {
    // computed at some points only: compared with the field itself, also next to the nuclei
    const auto d = std::make_shared<Document>(read_file(TEST_DATA "water-ccpvdz.molden"));
    const std::unique_ptr<Field> v = make_field(*d, {FieldKind::potential, -1, 0});
    CHECK(v->slow);
    SlicePlane p;
    p.centre = {0.1, 0.03, -0.2};
    p.right = {0, 1, 0};
    p.up = {0, 0, 1};
    p.half_width = 7;
    const Slice s = compute_slice(*v, p, 300);
    const double step = 14.0 / 299;
    double worst = 0;
    int checked = 0;
    for (int j = 0; j < 300; j += 7)
        for (int i = j % 5; i < 300; i += 7) {
            const double exact = v->value(p.centre + p.right * (i * step - 7) + p.up * (7 - j * step));
            if (std::fabs(exact) > 2) continue;
            worst = std::max(worst, std::fabs(static_cast<double>(s.values[static_cast<std::size_t>(j * 300 + i)]) - exact) / std::max(0.02, std::fabs(exact)));
            ++checked;
        }
    CHECK(checked > 1000);
    CHECK_NEAR(worst, 0, 0.03);
}

TEST_MAIN
