// What a window does: the camera, picking, measuring, sequences, modes, surfaces.
#include "check.h"
#include "psiview/analysis.h"
#include "psiview/readers.h"
#include "psiview/text.h"
#include "psiview/viewer.h"

using namespace psiview;

namespace {

std::shared_ptr<const Document> open(const char* name) { return std::make_shared<Document>(read_file(std::string(EXAMPLES) + name)); }

Vec3 times(const float m[16], const Vec3& p, double w, double* out_w = nullptr) {
    double r[4];
    for (int i = 0; i < 4; ++i) r[i] = m[i] * p.x + m[4 + i] * p.y + m[8 + i] * p.z + m[12 + i] * w;
    if (out_w) *out_w = r[3];
    return {r[0], r[1], r[2]};
}

}  // namespace

TEST(screen_and_space) {
    for (bool perspective : {true, false}) {
        Viewer v;
        Style s;
        s.perspective = perspective;
        v.set_style(s);
        v.set_viewport({1200, 800, 280, 52, 300, 0});
        v.set_document(open("caffeine.out"));
        v.camera().turn_about({0.3, 0.7, 0.2}, 0.8);
        const pv_uniforms u = v.uniforms(2400, 1600, true, 0);
        for (const Vec3& p : v.positions()) {
            double x, y, w;
            CHECK(v.camera().project(p, v.viewport(), x, y));
            // the matrices of the graphics card say the same
            const Vec3 clip = times(u.projection, times(u.view, p, 1), 1, &w);
            CHECK_NEAR((clip.x / w + 1) / 2 * 1200, x, 1e-2);
            CHECK_NEAR((1 - clip.y / w) / 2 * 800, y, 1e-2);
            CHECK(clip.z / w > 0 && clip.z / w < 1);
            // back from the depth to the point in front of the camera
            double q;
            const Vec3 back = times(u.inverse_projection, clip / w, 1, &q);
            CHECK_NEAR(distance(back / q, v.camera().to_camera(p)), 0, 2e-2);
            // the ray through the pixel meets the atom
            const Ray ray = v.camera().ray(x, y, v.viewport());
            const Vec3 c = v.camera().to_camera(p) - ray.origin;
            CHECK_NEAR(length(cross(c, ray.direction)), 0, 1e-6);
        }
    }
}

TEST(everything_is_in_the_free_part_of_the_view) {
    for (const char* name : {"caffeine.out", "water.out", "hydrogen-peroxide-torsion.out"})
        for (const Viewport& port : {Viewport{1200, 800, 280, 52, 300, 0}, Viewport{500, 900, 0, 0, 0, 200}}) {
            Viewer v;
            v.set_viewport(port);
            v.set_document(open(name));
            for (const Vec3& p : v.positions()) {
                double x, y;
                CHECK(v.camera().project(p, port, x, y));
                CHECK(x > port.left && x < port.width - port.right && y > port.top && y < port.height - port.bottom);
            }
        }
}

TEST(picking_and_measuring) {
    Viewer v;
    v.set_viewport({900, 700});
    v.set_document(open("water.out"));
    const auto click = [&](int atom) {
        double x, y;
        v.camera().project(v.positions()[static_cast<std::size_t>(atom)], v.viewport(), x, y);
        v.click(x, y);
    };
    CHECK_EQ(v.measurement(), "");
    click(0);
    CHECK(v.measurement().find("O1  (") == 0);
    click(1);
    CHECK_EQ(v.measurement(), "Distance O1–H2  " + pretty(measure_distance(v.positions()[0], v.positions()[1]), 4) + " Å");
    CHECK(v.measurement().find("0.96") != std::string::npos);
    click(0);   // again: no longer picked
    CHECK_EQ(v.selection().size(), 1u);
    v.select({1, 0, 2});
    CHECK(v.measurement().find("Angle H2–O1–H3  10") == 0);
    v.keep_measurement();
    CHECK_EQ(v.kept_measurements(), 1u);
    CHECK(v.selection().empty());
    v.update();
    CHECK(!v.cylinders().empty());
    v.click(5, 5);   // beside the molecule
    v.clear_measurements();
    CHECK_EQ(v.kept_measurements(), 0u);
    // a fifth atom starts again
    v.set_document(open("benzene.out"));
    v.select({0, 1, 2, 3});
    CHECK(v.measurement().find("Dihedral") == 0);
    double x, y;
    v.camera().project(v.positions()[8], v.viewport(), x, y);
    v.click(x, y);
    CHECK_EQ(v.selection().size(), 1u);
    v.select({99, -1, 3, 3});
    CHECK_EQ(v.selection().size(), 1u);
}

TEST(dragging) {
    Viewer v;
    v.set_viewport({900, 700});
    v.set_document(open("ethylene.out"));
    const ViewState start = v.camera().state;
    v.press(450, 350);
    v.drag(500, 350, 0.01);
    // to the right: what faces the viewer moves right
    const Vec3 front = v.camera().state.rotation.rotate(start.rotation.conjugate().rotate({0, 0, 1}));
    CHECK(front.x > 0.1 && std::fabs(front.y) < 1e-9);
    v.release(1.0);
    CHECK(!v.advance(1.1));   // released at rest
    v.press(450, 350);
    for (int k = 1; k < 6; ++k) v.drag(450 + 20 * k, 350, 2 + 0.01 * k);
    v.release(2.06);
    CHECK(v.advance(2.07));   // thrown: it turns on, and comes to rest
    double t = 2.07;
    while (v.advance(t += 0.016) && t < 10) {}
    CHECK(t < 6);
    const double d = v.camera().state.distance;
    v.zoom(2);
    CHECK_NEAR(v.camera().state.distance, d / 2, 1e-9);
    v.press(100, 100);
    v.drag_move(150, 100);
    double x, y;
    v.camera().project(start.target, v.viewport(), x, y);
    CHECK_NEAR(x, 500, 1);
    v.reset_view(true);
    t = 20;
    v.advance(t);
    while (v.advance(t += 0.016) && t < 30) {}
    CHECK_NEAR(distance(v.camera().state.target, start.target), 0, 1e-9);
    CHECK_NEAR(v.camera().state.distance, start.distance, 1e-9);
}

TEST(sequences) {
    Viewer v;
    v.set_viewport({900, 700});
    const auto d = open("hydrogen-peroxide-torsion.out");
    v.set_document(d);
    v.show_frame(0, 5, false);
    CHECK_EQ(v.frame(), 5);
    CHECK_NEAR(distance(v.positions()[3], d->sequences[0].frames[5].positions[3]), 0, 1e-12);
    v.show_frame(0, 5.5, false);
    CHECK_NEAR(distance(v.positions()[3], lerp(d->sequences[0].frames[5].positions[3], d->sequences[0].frames[6].positions[3], 0.5)), 0, 1e-12);
    // a step glides
    v.show_frame(0, 6);
    double t = 1;
    CHECK(v.advance(t));
    v.advance(t += 0.1);
    CHECK(distance(v.positions()[3], d->sequences[0].frames[6].positions[3]) > 1e-3);
    while (v.advance(t += 0.05) && t < 3) {}
    CHECK_NEAR(distance(v.positions()[3], d->sequences[0].frames[6].positions[3]), 0, 1e-12);
    // playing runs to the end, waits and starts again
    v.show_frame(0, 15, false);
    v.set_speed(10);
    v.play_sequence(true);
    bool end = false, again = false;
    for (int k = 0; k < 200; ++k) {
        CHECK(v.advance(t += 0.02));
        end = end || v.frame() == 18;
        again = again || (end && v.frame() == 0);
    }
    CHECK(end && again);
    v.play_sequence(false);
    CHECK(!v.advance(t += 0.02));
    v.show_frame(7, 0);   // no such sequence
    CHECK_EQ(v.sequence(), 0);
}

TEST(normal_modes) {
    Viewer v;
    v.set_viewport({900, 700});
    const auto d = open("water.out");
    v.set_document(d);
    v.show_mode(1);
    CHECK(v.playing());
    double t = 0, largest = 0;
    v.advance(t);
    for (int k = 0; k < 400; ++k) {
        v.advance(t += 0.01);
        for (std::size_t i = 0; i < 3; ++i) largest = std::max(largest, distance(v.positions()[i], d->vibrations.equilibrium[i]));
    }
    // a quarter of the bond length at amplitude 1
    CHECK_NEAR(largest, 0.25 * distance(d->positions[0], d->positions[1]), 0.01);
    v.update();
    CHECK(!v.vertices().empty());   // the arrows
    v.set_arrows(false);
    v.update();
    CHECK(v.vertices().empty());
    v.play_mode(false);
    CHECK(!v.advance(t += 0.01));
    CHECK_NEAR(distance(v.positions()[0], d->vibrations.equilibrium[0]), 0, 1e-12);
    v.show_mode(-1);
    CHECK_EQ(v.mode(), -1);
}

TEST(a_surface_belongs_to_its_geometry) {
    Viewer v;
    v.set_viewport({900, 700});
    const auto d = open("water.out");
    v.set_document(d);
    const SampledField f(d, {FieldKind::orbital, 0, 4});
    v.set_surface(std::make_shared<Surface>(compute_surface(*f.field, f.survey, {0.05, 60000, true})));
    v.update();
    CHECK_EQ(v.layers().size(), 2u);
    v.show_frame(0, 0, false);   // the start of the optimisation
    v.update();
    CHECK_EQ(v.layers().size(), 0u);
    v.show_frame(0, 99, false);  // its end: the geometry of the orbitals
    v.update();
    CHECK_EQ(v.layers().size(), 2u);
    v.show_mode(0);
    v.update();
    CHECK_EQ(v.layers().size(), 0u);
    v.show_molecule();
    for (double t = 0; v.advance(t); t += 0.05) {}
    v.update();
    CHECK_EQ(v.layers().size(), 2u);
    // the colours follow the palette and the sign
    const float blue = v.layers()[0].look.colour[2];
    Style s = v.style();
    s.swap_colours = true;
    v.set_style(s);
    v.update();
    CHECK(v.layers()[0].look.colour[2] < blue);
    // a surface and a slice that are ready only while another geometry is shown wait for theirs
    const auto surface = v.surface();
    v.set_surface(nullptr);
    v.update();
    CHECK(v.layers().empty());
    v.show_frame(0, 0, false);
    v.update();
    v.set_surface(surface);
    v.set_paint_range(0.1);
    v.set_slice(std::make_shared<Slice>(compute_slice(*f.field, v.slice_plane(0, 0), 32)), {});
    v.update();
    CHECK(v.layers().empty());
    CHECK(!v.slice_place());
    const auto version = v.slice_version();
    v.show_frame(0, 99, false);
    v.update();
    CHECK_EQ(v.layers().size(), 2u);
    CHECK(v.slice_place().has_value());
    CHECK(v.slice_version() > version);
    v.show_mode(0);
    v.update();
    CHECK(!v.slice_place());
}

TEST(styles) {
    Viewer v;
    v.set_viewport({900, 700});
    v.set_document(open("ethylene.out"));
    v.update();
    CHECK_EQ(v.spheres().size(), 6u);
    CHECK_EQ(v.cylinders().size(), 6u);   // four C–H bonds and a double bond
    Style s;
    s.multiple_bonds = false;
    v.set_style(s);
    v.update();
    CHECK_EQ(v.cylinders().size(), 5u);
    s.hydrogens = false;
    v.set_style(s);
    v.update();
    CHECK_EQ(v.spheres().size(), 2u);
    CHECK_EQ(v.cylinders().size(), 1u);
    s = {};
    s.representation = Representation::spheres;
    v.set_style(s);
    v.update();
    CHECK(v.cylinders().empty());
    CHECK_NEAR(v.spheres()[0].radius * kBohrInAngstrom, 1.70, 1e-5);
    s.representation = Representation::hidden;
    v.set_style(s);
    v.update();
    CHECK(v.spheres().empty());
    s = {};
    s.labels = LabelKind::numbered;
    s.bond_lengths = true;
    s.axes = true;
    v.set_style(s);
    int atoms = 0, plates = 0, plain = 0;
    for (const pv_label& l : v.labels()) (l.kind == PV_LABEL_ATOM ? atoms : (l.kind == PV_LABEL_PLATE ? plates : plain))++;
    CHECK(atoms >= 4 && atoms <= 6);
    CHECK_EQ(plates, 5);
    CHECK_EQ(plain, 3);
    CHECK_EQ(v.lines().size(), 3u);
    // the versions tell the renderers what to load again
    v.update();
    const auto geometry = v.geometry_version(), picture = v.picture_version();
    v.zoom(1.1);
    v.update();
    CHECK_EQ(v.geometry_version(), geometry);
    CHECK(v.picture_version() > picture);
}

TEST(slices_and_planes) {
    Viewer v;
    v.set_viewport({900, 700});
    const auto d = open("formaldehyde.out");
    v.set_document(d);
    CHECK_EQ(v.plane_name(0), "Molecular plane");
    CHECK_EQ(v.plane_name(1), "Principal axes 1, 3");
    CHECK_EQ(v.plane_name(3), "Three picked atoms");
    v.select({0, 1, 2});
    CHECK(v.plane_name(3).find("Through ") == 0);
    const SlicePlane p = v.slice_plane(3, 0);
    for (int i : {0, 1, 2}) CHECK_NEAR(dot(d->positions[static_cast<std::size_t>(i)] - p.centre, p.normal()), 0, 1e-6);
    CHECK_NEAR(dot(v.slice_plane(0, 1.5).centre - v.slice_plane(0, 0).centre, v.slice_plane(0, 0).normal()), 1.5, 1e-12);
    const SampledField f(d, {FieldKind::orbital, 0, 7});
    v.set_slice(std::make_shared<Slice>(compute_slice(*f.field, v.slice_plane(0, 0), 64)), {});
    CHECK_EQ(v.slice_image().width, 64);
    v.face_slice();
    for (double t = 0; v.advance(t); t += 0.05) {}
    CHECK_NEAR(distance(v.camera().state.rotation.rotate(v.slice_place()->normal()), {0, 0, 1}), 0, 1e-9);
    v.clear_slice();
    CHECK(!v.slice_place());
    // the π* orbital is zero in the plane of the molecule, not above it
    const SampledField lumo(d, {FieldKind::orbital, 0, 8});
    CHECK(slice_note(compute_slice(*lumo.field, v.slice_plane(0, 0), 64), 0.05).find("nodal") != std::string::npos);
    CHECK_EQ(slice_note(compute_slice(*lumo.field, v.slice_plane(0, 1), 64), 0.05), "");
}

TEST(without_a_document) {
    Viewer v;
    v.set_viewport({900, 700});
    v.update();
    v.click(10, 10);
    v.hover(10, 10);
    v.show_mode(3);
    v.show_frame(0, 0);
    v.play_sequence(true);
    v.reset_view();
    v.face_slice();
    v.advance(1);
    CHECK(v.labels().empty());
    CHECK(std::isfinite(v.uniforms(900, 700, false, 3).projection[0]));
}

TEST_MAIN
