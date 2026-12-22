// The C interface, as Swift uses it.
#include <cstring>
#include <nlohmann/json.hpp>
#include <thread>

#include "check.h"
#include "psiview_c.h"

using nlohmann::json;

namespace {

std::string take(char* s) {
    const std::string r = s ? s : "";
    pv_string_free(s);
    return r;
}

}  // namespace

TEST(layout_for_the_graphics_card) {
    CHECK_EQ(sizeof(pv_sphere), 48u);
    CHECK_EQ(sizeof(pv_cylinder), 80u);
    CHECK_EQ(sizeof(pv_vertex), 48u);
    CHECK_EQ(sizeof(pv_line), 48u);
    CHECK_EQ(sizeof(pv_uniforms), 3 * 64u + 10 * 16u);
    CHECK_EQ(sizeof(pv_surface_uniforms), 32u);
}

TEST(a_session) {
    char* error = nullptr;
    pv_document* d = pv_document_open(EXAMPLES "allyl-radical.out", &error);
    CHECK(d && !error);
    const json j = json::parse(take(pv_document_json(d)));
    CHECK_EQ(j["title"].get<std::string>(), "allyl radical");
    CHECK_EQ(j["atoms"].size(), 8u);
    CHECK_EQ(j["orbitalSets"].size(), 2u);
    CHECK_EQ(j["fields"].size(), 3u);
    CHECK(j["orbitalSets"][0]["orbitals"][0]["energy"].get<double>() < -10);
    CHECK(take(pv_document_xyz(d, -1, 0)).find("8\nallyl radical\n") == 0);

    pv_viewer* v = pv_viewer_create();
    pv_viewer_set_document(v, d);
    pv_document_free(d);   // the viewer keeps it
    d = pv_document_open(EXAMPLES "allyl-radical.out", nullptr);
    pv_viewer_set_viewport(v, 800, 600, 0, 0, 0, 0);
    pv_style s;
    pv_style_default(&s);
    s.labels = 1;
    pv_viewer_set_style(v, &s);

    pv_field* f = nullptr;
    pv_surface* surface = nullptr;
    pv_slice* slice = nullptr;
    double plane[10];
    pv_slice_plane(v, 0, 0, plane);
    // the work of a background thread
    std::thread([&] {
        f = pv_field_create(d, PV_FIELD_SPIN, -1, 0, nullptr, nullptr);
        surface = pv_surface_create(f, pv_field_default_level(f), 80000, nullptr, nullptr, nullptr);
        slice = pv_slice_compute(f, plane, 100, nullptr, nullptr);
    }).join();
    CHECK(f && surface && slice);
    CHECK(pv_field_signed(f));
    CHECK(pv_surface_triangles(surface) > 1000);
    pv_viewer_set_surface(v, surface, 0);
    pv_viewer_set_slice(v, slice, 0.005, true, true, 0.9);
    char* note = pv_slice_note(slice, 1e9);   // nothing reaches that
    CHECK(std::string(note).find("nodal plane") != std::string::npos);
    pv_string_free(note);
    note = pv_slice_note(slice, 1e-5);
    CHECK_EQ(std::string(note), "");
    pv_string_free(note);
    note = pv_surface_note(f, PV_FIELD_SPIN, -1, 0, pv_field_default_level(f), surface);
    CHECK(std::string(note).find("Spin density. The surface encloses ") == 0 && std::string(note).find("% of the spin density.") != std::string::npos);
    pv_string_free(note);
    note = pv_surface_note(f, PV_FIELD_ORBITAL, 99, 99, 0.05, nullptr);   // no such orbital
    CHECK_EQ(std::string(note), "");
    pv_string_free(note);
    pv_surface_free(surface);
    pv_slice_free(slice);

    pv_picture p;
    pv_viewer_picture(v, &p);
    CHECK_EQ(p.sphere_count, 8);
    CHECK_EQ(p.layer_count, 2);
    CHECK_EQ(p.slice_size, 100);
    pv_layer l;
    pv_viewer_layer(v, 1, &l);
    CHECK(l.vertex_count > 100 && l.triangle_count > 100 && !l.colours);
    pv_label labels[4];
    CHECK_EQ(pv_viewer_labels(v, labels, 4), 8);
    CHECK_EQ(std::string(labels[0].text), "C");
    pv_uniforms u;
    pv_viewer_uniforms(v, 1600, 1200, 0, false, &u);
    CHECK_NEAR(u.options[2], 2, 1e-6);
    pv_viewer_set_surface(v, nullptr, 0);
    pv_viewer_set_slice(v, nullptr, 0, false, false, 0);
    pv_viewer_picture(v, &p);
    CHECK(p.layer_count == 0 && !p.slice);
    pv_field_free(f);
    pv_viewer_free(v);
    pv_document_free(d);
}

TEST(errors_have_messages) {
    char* error = nullptr;
    CHECK(!pv_document_open("/nonexistent.xyz", &error));
    CHECK(take(error).find("cannot be opened") != std::string::npos);
    const char* text = "2\n\nH 0 0 0\n";
    CHECK(!pv_document_read(text, std::strlen(text), "h.xyz", &error));
    CHECK(take(error).find("ends after 1 of 2") != std::string::npos);
    pv_document* d = pv_document_hydrogen(1, 3);
    CHECK(d);
    CHECK(!pv_field_create(d, PV_FIELD_DENSITY, -1, 0, nullptr, &error));
    CHECK(take(error).find("density cannot be formed") != std::string::npos);
    CHECK(!pv_field_create(d, PV_FIELD_ORBITAL, 0, 500, nullptr, &error));
    pv_string_free(error);
    // a cancelled computation has no message
    pv_task* t = pv_task_create();
    pv_task_cancel(t);
    CHECK(!pv_field_create(d, PV_FIELD_ORBITAL, 0, 3, t, &error));
    CHECK(!error);
    CHECK(pv_task_cancelled(t));
    pv_task_free(t);
    pv_document_free(d);
    CHECK(!pv_document_json(nullptr));
}

TEST(exports) {
    pv_document* d = pv_document_open(EXAMPLES "ethylene.out", nullptr);
    pv_field* f = pv_field_create(d, PV_FIELD_ORBITAL, 0, 7, nullptr, nullptr);
    const std::string cube = take(pv_field_cube(d, f, 20000, "HOMO", 8, nullptr));
    char* error = nullptr;
    pv_document* again = pv_document_read(cube.data(), cube.size(), "homo.cube", &error);
    CHECK(again && !error);
    CHECK_EQ(json::parse(take(pv_document_json(again)))["volumes"].size(), 1u);
    pv_document_free(again);
    pv_surface* s = pv_surface_create(f, 0.05, 40000, nullptr, nullptr, nullptr);
    char* mtl = nullptr;
    const std::string obj = take(pv_surface_obj(s, 0, "homo.mtl", &mtl));
    CHECK(obj.find("mtllib homo.mtl") != std::string::npos && obj.find("o negative") != std::string::npos);
    CHECK(take(mtl).find("newmtl positive") != std::string::npos);
    pv_surface_free(s);
    pv_field_free(f);
    pv_document_free(d);
}

TEST_MAIN
