// The C interface (psiview_c.h) over the C++ classes.
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <nlohmann/json.hpp>

#include "psiview/analysis.h"
#include "psiview/elements.h"
#include "psiview/export.h"
#include "psiview/readers.h"
#include "psiview/text.h"
#include "psiview/viewer.h"
#include "psiview/writers.h"
#include "psiview_c.h"

#ifndef PSIVIEW_VERSION
#define PSIVIEW_VERSION "1.0"
#endif

using namespace psiview;
using nlohmann::json;

struct pv_document {
    std::shared_ptr<const Document> d;
};
struct pv_task {
    Task t;
};
struct pv_field {
    std::shared_ptr<const SampledField> f;
};
struct pv_surface {
    std::shared_ptr<const Surface> s;
};
struct pv_slice {
    std::shared_ptr<const Slice> s;
};
struct pv_viewer {
    Viewer v;
};
struct pv_scene {
    Scene s;
};
struct pv_file {
    std::string content;
};

namespace {

inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }

char* copy(const std::string& s) {
    char* p = static_cast<char*>(std::malloc(s.size() + 1));
    if (p) std::memcpy(p, s.c_str(), s.size() + 1);
    return p;
}

// Runs a computation; an exception becomes the message, a cancelled one NULL without a message.
template <class F>
auto guarded(char** error, F&& f) -> decltype(f()) {
    if (error) *error = nullptr;
    try {
        return f();
    } catch (const Cancelled&) {
    } catch (const std::bad_alloc&) {
        if (error) *error = copy("There is not enough memory.");
    } catch (const std::exception& e) {
        if (error) *error = copy(e.what());
    } catch (...) {
        if (error) *error = copy("An unexpected error occurred.");
    }
    return {};
}

json value(double x) { return has(x) && std::isfinite(x) ? json(x) : json(nullptr); }

void put(float* rgb, const Colour& c) {
    rgb[0] = c.r;
    rgb[1] = c.g;
    rgb[2] = c.b;
}

const Task* task_of(pv_task* t) { return t ? &t->t : nullptr; }

}  // namespace

extern "C" {

void pv_string_free(char* s) { std::free(s); }
const char* pv_version(void) { return PSIVIEW_VERSION; }

// ---------------------------------------------------------------------------------------------- documents

pv_document* pv_document_open(const char* path, char** error) {
    return guarded(error, [&]() -> pv_document* { return new pv_document{std::make_shared<Document>(read_file(path ? path : ""))}; });
}

pv_document* pv_document_read(const char* content, size_t size, const char* name, char** error) {
    return guarded(error, [&]() -> pv_document* {
        return new pv_document{std::make_shared<Document>(read_text(std::string(content ? content : "", content ? size : 0), name ? name : ""))};
    });
}

pv_document* pv_document_hydrogen(int Z, int shells) {
    return guarded(nullptr, [&]() -> pv_document* { return new pv_document{std::make_shared<Document>(hydrogen_document(Z, shells))}; });
}

void pv_document_free(pv_document* d) { delete d; }

char* pv_document_json(const pv_document* doc) {
    if (!doc) return nullptr;
    return guarded(nullptr, [&]() -> char* {
        const Document& d = *doc->d;
        json j = {{"title", d.title}, {"name", d.name}, {"format", d.format}, {"program", d.program}, {"level", d.level}, {"formula", d.formula()},
                  {"charge", d.charge}, {"multiplicity", d.multiplicity}, {"hasCharge", d.has_charge}, {"warnings", d.warnings}, {"bondCount", d.bonds.size()}};
        json atoms = json::array();
        for (std::size_t i = 0; i < d.atoms.size(); ++i) {
            const Vec3 r = d.positions[i] * kBohrInAngstrom;
            atoms.push_back({{"symbol", d.symbol(i)}, {"Z", d.atoms[i].Z}, {"name", d.atom_name(i)}, {"x", r.x}, {"y", r.y}, {"z", r.z}, {"charge", value(d.atoms[i].charge)}});
        }
        j["atoms"] = std::move(atoms);
        json properties = json::array();
        for (const auto& [name, text] : d.properties) properties.push_back({name, text});
        j["properties"] = std::move(properties);
        json sequences = json::array();
        static const char* const kinds[] = {"optimisation", "transitionState", "scan", "trajectory"};
        for (const Sequence& s : d.sequences) {
            json frames = json::array();
            for (const Frame& f : s.frames) frames.push_back({{"label", f.label}, {"energy", value(f.energy)}, {"parameter", value(f.parameter)}});
            sequences.push_back({{"title", s.title}, {"kind", kinds[static_cast<int>(s.kind)]}, {"parameter", s.parameter}, {"unit", s.unit}, {"frames", std::move(frames)}});
        }
        j["sequences"] = std::move(sequences);
        json modes = json::array();
        for (const NormalMode& m : d.vibrations.modes)
            modes.push_back({{"wavenumber", m.wavenumber}, {"symmetry", unicode_formula(m.symmetry)}, {"reducedMass", value(m.reduced_mass)},
                             {"forceConstant", value(m.force_constant)}, {"irIntensity", value(m.ir_intensity)}});
        j["modes"] = std::move(modes);
        json sets = json::array();
        for (const OrbitalSet& s : d.orbitals.sets) {
            json orbitals = json::array();
            for (const Orbital& o : s.orbitals)
                orbitals.push_back({{"number", o.number}, {"energy", value(o.energy)}, {"occupation", o.occupation}, {"label", o.label}, {"symmetry", o.symmetry}});
            sets.push_back({{"title", s.title}, {"note", s.note}, {"spin", s.spin == OrbitalSet::Spin::alpha ? "alpha" : (s.spin == OrbitalSet::Spin::beta ? "beta" : "")},
                            {"natural", s.natural}, {"hydrogenic", !s.hydrogenic.empty()}, {"orbitals", std::move(orbitals)}});
        }
        j["orbitalSets"] = std::move(sets);
        j["basis"] = {{"name", d.orbitals.basis.name}, {"functions", d.orbitals.basis.size}, {"shells", d.orbitals.basis.shells.size()}};
        json volumes = json::array();
        static const char* const volume_kinds[] = {"orbital", "density", "potential", "other"};
        for (const auto& v : d.volumes)
            volumes.push_back({{"title", v->title}, {"kind", volume_kinds[static_cast<int>(v->kind)]}, {"signed", v->is_signed}, {"minimum", v->minimum}, {"maximum", v->maximum},
                               {"grid", {v->grid.n[2], v->grid.n[1], v->grid.n[0]}}});
        j["volumes"] = std::move(volumes);
        json fields = json::array();
        for (const DerivedField& f : derived_fields(d)) fields.push_back({{"kind", static_cast<int>(f.choice.kind)}, {"a", f.choice.a}, {"title", f.title}});
        j["fields"] = std::move(fields);
        return copy(j.dump(-1, ' ', false, json::error_handler_t::replace));
    });
}

const char* pv_file_extensions(void) {
    static const std::string list = [] {
        std::string s;
        for (const std::string& e : file_extensions()) s += (s.empty() ? "" : " ") + e;
        return s;
    }();
    return list.c_str();
}

char* pv_document_xyz(const pv_document* doc, int sequence, int frame) {
    if (!doc) return nullptr;
    return guarded(nullptr, [&]() -> char* {
        const Document& d = *doc->d;
        if (sequence < 0 || idx(sequence) >= d.sequences.size()) return copy(write_xyz(d, d.positions, d.title));
        const Sequence& s = d.sequences[idx(sequence)];
        if (frame < 0) return copy(write_xyz(d, s));
        const Frame& f = s.frames[std::min(idx(frame), s.frames.size() - 1)];
        return copy(write_xyz(d, f.positions, d.title + ", " + f.label + (has(f.energy) ? format(", E = %.10f", f.energy) : "")));
    });
}

// ---------------------------------------------------------------------------------------------- computations

pv_task* pv_task_create(void) { return new pv_task; }
void pv_task_cancel(pv_task* t) {
    if (t) t->t.cancelled = true;
}
bool pv_task_cancelled(const pv_task* t) { return t && t->t.cancelled; }
double pv_task_progress(const pv_task* t) { return t ? static_cast<double>(t->t.progress) : 0; }
void pv_task_free(pv_task* t) { delete t; }

pv_field* pv_field_create(const pv_document* d, int kind, int a, int b, pv_task* task, char** error) {
    if (!d || kind < 0 || kind > 4) return nullptr;
    return guarded(error, [&]() -> pv_field* {
        return new pv_field{std::make_shared<SampledField>(d->d, FieldChoice{static_cast<FieldKind>(kind), a, b}, task_of(task))};
    });
}
void pv_field_free(pv_field* f) { delete f; }
bool pv_field_signed(const pv_field* f) { return f && f->f->field->is_signed; }
double pv_field_largest(const pv_field* f) { return f ? f->f->survey.largest() : 0; }
double pv_field_enclosed(const pv_field* f, double level) { return f ? f->f->survey.enclosed(level) : kNone; }
double pv_field_level_for(const pv_field* f, double share) { return f ? f->f->survey.level_for(share) : kNone; }
double pv_field_default_level(const pv_field* f) { return f ? f->f->default_level() : 0.05; }

pv_surface* pv_surface_create(const pv_field* f, double level, int max_points, const pv_field* paint, pv_task* task, char** error) {
    if (!f) return nullptr;
    return guarded(error, [&]() -> pv_surface* {
        SurfaceOptions o;
        o.level = level;
        if (max_points > 0) o.max_points = max_points;
        auto s = std::make_shared<Surface>(compute_surface(*f->f->field, f->f->survey, o, task_of(task)));
        if (paint) {
            paint_mesh(s->positive, *paint->f->field, task_of(task));
            paint_mesh(s->negative, *paint->f->field, task_of(task));
        }
        return new pv_surface{std::move(s)};
    });
}
void pv_surface_free(pv_surface* s) { delete s; }
int pv_surface_triangles(const pv_surface* s) { return s ? static_cast<int>(s->s->positive.triangle_count() + s->s->negative.triangle_count()) : 0; }
void pv_surface_range(const pv_surface* s, double* low, double* high) {
    double lo = 0, hi = 0;
    bool first = true;
    if (s)
        for (const Mesh* m : {&s->s->positive, &s->s->negative})
            for (float x : m->values) {
                lo = first ? static_cast<double>(x) : std::min(lo, static_cast<double>(x));
                hi = first ? static_cast<double>(x) : std::max(hi, static_cast<double>(x));
                first = false;
            }
    if (low) *low = lo;
    if (high) *high = hi;
}
bool pv_surface_cut(const pv_surface* s) { return s && s->s->cut; }
char* pv_surface_note(const pv_field* f, int kind, int a, int b, double level, const pv_surface* s) {
    if (!f || kind < 0 || kind > 4) return copy("");
    char* note = guarded(nullptr, [&] { return copy(surface_note(*f->f, {static_cast<FieldKind>(kind), a, b}, level, s ? s->s.get() : nullptr)); });
    return note ? note : copy("");
}

void pv_slice_plane(const pv_viewer* v, int choice, double offset, double plane[10]) {
    const SlicePlane p = v ? v->v.slice_plane(choice, offset) : SlicePlane{};
    for (int k = 0; k < 3; ++k) {
        plane[k] = p.centre[k];
        plane[3 + k] = p.right[k];
        plane[6 + k] = p.up[k];
    }
    plane[9] = p.half_width;
}
pv_slice* pv_slice_compute(const pv_field* f, const double plane[10], int size, pv_task* task, char** error) {
    if (!f || !plane) return nullptr;
    return guarded(error, [&]() -> pv_slice* {
        SlicePlane p;
        p.centre = {plane[0], plane[1], plane[2]};
        p.right = {plane[3], plane[4], plane[5]};
        p.up = {plane[6], plane[7], plane[8]};
        p.half_width = plane[9];
        return new pv_slice{std::make_shared<Slice>(compute_slice(*f->f->field, p, size, task_of(task)))};
    });
}
pv_slice* pv_slice_create(const pv_field* f, const pv_viewer* v, int choice, double offset, int size, pv_task* task, char** error) {
    double plane[10];
    pv_slice_plane(v, choice, offset, plane);
    return pv_slice_compute(f, plane, size, task, error);
}
void pv_slice_free(pv_slice* s) { delete s; }
double pv_slice_largest(const pv_slice* s) { return s ? s->s->largest : 0; }
char* pv_slice_note(const pv_slice* s, double level) { return copy(s ? slice_note(*s->s, level) : ""); }

char* pv_field_cube(const pv_document* d, const pv_field* f, int max_points, const char* title, int orbital, pv_task* task) {
    if (!d || !f) return nullptr;
    return guarded(nullptr, [&]() -> char* {
        Box box = f->f->survey.region(f->f->field->measure == Field::Measure::square ? 2e-3 : 1e-4);
        const bool unknown = box.empty();
        for (const Vec3& p : d->d->positions) box.add(p);
        box.grow(unknown ? 6 : 1.5);
        const Vec3 s = box.size();
        const double step = std::cbrt(s.x * s.y * s.z / std::max(max_points, 8000));
        const Grid g = Grid::over(box, step);
        return copy(write_cube(*d->d, d->d->positions, g, f->f->field->sample(g, task_of(task)), title ? title : "", orbital));
    });
}

char* pv_surface_obj(const pv_surface* s, int palette, bool swap_colours, double paint_range) {
    if (!s) return nullptr;
    return guarded(nullptr, [&]() -> char* {
        const Palette& p = palettes()[std::min(idx(std::max(palette, 0)), palettes().size() - 1)];
        return copy(write_obj({{"positive", &s->s->positive, swap_colours ? p.negative : p.positive}, {"negative", &s->s->negative, swap_colours ? p.positive : p.negative}}, paint_range));
    });
}

// ---------------------------------------------------------------------------------------------- the viewer

pv_viewer* pv_viewer_create(void) { return new pv_viewer; }
pv_viewer* pv_viewer_copy(const pv_viewer* v) { return v ? new pv_viewer{v->v} : nullptr; }
void pv_viewer_free(pv_viewer* v) { delete v; }
void pv_viewer_set_document(pv_viewer* v, const pv_document* d) { v->v.set_document(d ? d->d : nullptr); }

void pv_style_default(pv_style* s) {
    const Style d;
    *s = {};
    s->representation = static_cast<int>(d.representation);
    s->labels = static_cast<int>(d.labels);
    s->background = static_cast<int>(d.background);
    s->surface = static_cast<int>(d.surface);
    s->palette = d.palette;
    s->bond_lengths = d.bond_lengths;
    s->hydrogens = d.hydrogens;
    s->multiple_bonds = d.multiple_bonds;
    s->dark = d.dark;
    s->perspective = d.perspective;
    s->depth_cue = d.depth_cue;
    s->occlusion = d.occlusion;
    s->outlines = d.outlines;
    s->axes = d.axes;
    s->swap_colours = d.swap_colours;
    s->atom_scale = d.atom_scale;
    s->bond_scale = d.bond_scale;
    s->opacity = d.opacity;
}

void pv_viewer_set_style(pv_viewer* v, const pv_style* s) {
    const auto within = [](int x, int n) { return std::max(0, std::min(x, n - 1)); };
    Style t;
    t.representation = static_cast<Representation>(within(s->representation, 5));
    t.labels = static_cast<LabelKind>(within(s->labels, 4));
    t.background = static_cast<Background>(within(s->background, 4));
    t.surface = static_cast<SurfaceLook>(within(s->surface, 3));
    t.palette = within(s->palette, static_cast<int>(palettes().size()));
    t.bond_lengths = s->bond_lengths;
    t.hydrogens = s->hydrogens;
    t.multiple_bonds = s->multiple_bonds;
    t.dark = s->dark;
    t.perspective = s->perspective;
    t.depth_cue = s->depth_cue;
    t.occlusion = s->occlusion;
    t.outlines = s->outlines;
    t.axes = s->axes;
    t.swap_colours = s->swap_colours;
    t.atom_scale = clamp(s->atom_scale, 0.2, 3);
    t.bond_scale = clamp(s->bond_scale, 0.2, 3);
    t.opacity = clamp(s->opacity, 0.05, 1);
    v->v.set_style(t);
}

bool pv_viewer_dark(const pv_viewer* v) { return v->v.dark_background(); }
int pv_palette_count(void) { return static_cast<int>(palettes().size()); }
const char* pv_palette_name(int k) { return palettes()[std::min(idx(std::max(k, 0)), palettes().size() - 1)].name; }
void pv_palette_colours(int k, float positive[3], float negative[3]) {
    const Palette& p = palettes()[std::min(idx(std::max(k, 0)), palettes().size() - 1)];
    put(positive, p.positive);
    put(negative, p.negative);
}
void pv_potential_colour(double t, float rgb[3]) { put(rgb, potential_colour(t)); }

void pv_viewer_show_molecule(pv_viewer* v) { v->v.show_molecule(); }
void pv_viewer_show_frame(pv_viewer* v, int sequence, double position) { v->v.show_frame(sequence, position); }
void pv_viewer_play_sequence(pv_viewer* v, bool on) { v->v.play_sequence(on); }
void pv_viewer_set_speed(pv_viewer* v, double f) { v->v.set_speed(f); }
void pv_viewer_show_mode(pv_viewer* v, int mode) { v->v.show_mode(mode); }
void pv_viewer_play_mode(pv_viewer* v, bool on) { v->v.play_mode(on); }
void pv_viewer_set_amplitude(pv_viewer* v, double a) { v->v.set_amplitude(a); }
void pv_viewer_set_arrows(pv_viewer* v, bool on) { v->v.set_arrows(on); }
bool pv_viewer_playing(const pv_viewer* v) { return v->v.playing(); }
int pv_viewer_sequence(const pv_viewer* v) { return v->v.sequence(); }
int pv_viewer_mode(const pv_viewer* v) { return v->v.mode(); }
int pv_viewer_frame(const pv_viewer* v) { return v->v.frame(); }
double pv_viewer_position(const pv_viewer* v) { return v->v.position(); }

void pv_viewer_set_surface(pv_viewer* v, const pv_surface* s, double paint_range) { v->v.set_surface(s ? s->s : nullptr, paint_range); }
void pv_viewer_set_paint_range(pv_viewer* v, double range) { v->v.set_paint_range(range); }
void pv_viewer_set_slice(pv_viewer* v, const pv_slice* s, double level, bool contours, bool fill, double opacity) {
    if (!s) {
        v->v.clear_slice();
        return;
    }
    const Style& t = v->v.style();
    SliceStyle style;
    style.level = level;
    style.contours = contours;
    style.fill = fill;
    style.opacity = opacity;
    style.dark = v->v.dark_background();
    const Palette& p = palettes()[idx(t.palette)];
    style.positive = t.swap_colours ? p.negative : p.positive;
    style.negative = t.swap_colours ? p.positive : p.negative;
    v->v.set_slice(s->s, style);
}
char* pv_viewer_plane_name(const pv_viewer* v, int choice) { return copy(v->v.plane_name(choice)); }
void pv_viewer_face_slice(pv_viewer* v) { v->v.face_slice(); }

void pv_viewer_set_viewport(pv_viewer* v, double w, double h, double l, double t, double r, double b) { v->v.set_viewport({w, h, l, t, r, b}); }
void pv_viewer_press(pv_viewer* v, double x, double y) { v->v.press(x, y); }
void pv_viewer_drag(pv_viewer* v, double x, double y, double now) { v->v.drag(x, y, now); }
void pv_viewer_drag_move(pv_viewer* v, double x, double y) { v->v.drag_move(x, y); }
void pv_viewer_drag_roll(pv_viewer* v, double x, double y) { v->v.drag_roll(x, y); }
void pv_viewer_release(pv_viewer* v, double now) { v->v.release(now); }
void pv_viewer_zoom(pv_viewer* v, double factor) { v->v.zoom(factor); }
void pv_viewer_turn(pv_viewer* v, double right, double down) { v->v.turn(right, down); }
void pv_viewer_reset_view(pv_viewer* v, bool animate) { v->v.reset_view(animate); }
void pv_viewer_look_along(pv_viewer* v, int axis, bool behind) { v->v.look_along(std::max(0, std::min(axis, 2)), behind); }
void pv_viewer_set_turning(pv_viewer* v, bool on) { v->v.set_turning(on); }

int pv_viewer_atom_at(const pv_viewer* v, double x, double y) { return v->v.atom_at(x, y); }
bool pv_viewer_project_atom(const pv_viewer* v, int atom, double* x, double* y) {
    const std::vector<Vec3>& p = v->v.positions();
    return atom >= 0 && idx(atom) < p.size() && v->v.camera().project(p[idx(atom)], v->v.viewport(), *x, *y);
}
void pv_viewer_click(pv_viewer* v, double x, double y) { v->v.click(x, y); }
void pv_viewer_hover(pv_viewer* v, double x, double y) { v->v.hover(x, y); }
void pv_viewer_select(pv_viewer* v, const int* atoms, int count) { v->v.select(std::vector<int>(atoms, atoms + std::max(count, 0))); }
int pv_viewer_selection(const pv_viewer* v, int atoms[4]) {
    const std::vector<int>& s = v->v.selection();
    for (std::size_t k = 0; k < s.size() && k < 4; ++k) atoms[k] = s[k];
    return static_cast<int>(s.size());
}
char* pv_viewer_measurement(const pv_viewer* v) { return copy(v->v.measurement()); }
void pv_viewer_keep_measurement(pv_viewer* v) { v->v.keep_measurement(); }
void pv_viewer_clear_measurements(pv_viewer* v) { v->v.clear_measurements(); }
int pv_viewer_kept_measurements(const pv_viewer* v) { return static_cast<int>(v->v.kept_measurements()); }

// ---------------------------------------------------------------------------------------------- drawing

bool pv_viewer_advance(pv_viewer* v, double now) { return v->v.advance(now); }

void pv_viewer_picture(pv_viewer* viewer, pv_picture* p) {
    Viewer& v = viewer->v;
    v.update();
    *p = {};
    p->spheres = v.spheres().data();
    p->sphere_count = static_cast<int>(v.spheres().size());
    p->cylinders = v.cylinders().data();
    p->cylinder_count = static_cast<int>(v.cylinders().size());
    p->vertices = v.vertices().data();
    p->vertex_count = static_cast<int>(v.vertices().size());
    p->halos = v.halos().data();
    p->halo_count = static_cast<int>(v.halos().size());
    p->layer_count = static_cast<int>(v.layers().size());
    if (v.slice_place()) {
        const SlicePlane& s = *v.slice_place();
        p->slice = v.slice_image().rgba.data();
        p->slice_size = v.slice_image().width;
        for (int k = 0; k < 4; ++k) {
            const Vec3 c = s.centre + (s.right * (k % 2 ? 1 : -1) + s.up * (k < 2 ? 1 : -1)) * s.half_width;
            for (int i = 0; i < 3; ++i) p->slice_corners[k][i] = static_cast<float>(c[i]);
        }
    }
    p->geometry_version = v.geometry_version();
    p->slice_version = v.slice_version();
    p->picture_version = v.picture_version();
}

void pv_viewer_layer(const pv_viewer* v, int k, pv_layer* l) {
    const SurfaceLayer& s = v->v.layers()[idx(k)];
    *l = {};
    l->positions = s.mesh->positions.data();
    l->normals = s.mesh->normals.data();
    l->colours = s.colours.empty() ? nullptr : s.colours.data();
    l->vertex_count = static_cast<int>(s.mesh->vertex_count());
    l->triangles = s.mesh->triangles.data();
    l->triangle_count = static_cast<int>(s.mesh->triangle_count());
    l->version = s.version;
    l->look = s.look;
}

void pv_viewer_uniforms(const pv_viewer* v, double w, double h, int picture, bool transparent, pv_uniforms* u) { *u = v->v.uniforms(w, h, true, picture, transparent); }

int pv_viewer_labels(const pv_viewer* v, pv_label* out, int capacity) {
    const std::vector<pv_label> l = v->v.labels();
    for (std::size_t k = 0; k < l.size() && static_cast<int>(k) < capacity; ++k) out[k] = l[k];
    return static_cast<int>(l.size());
}

int pv_viewer_lines(const pv_viewer* v, pv_line* out, int capacity) {
    const std::vector<pv_line> l = v->v.lines();
    for (std::size_t k = 0; k < l.size() && static_cast<int>(k) < capacity; ++k) out[k] = l[k];
    return static_cast<int>(l.size());
}

// ---------------------------------------------------------------------------------------------- pictures as files

void pv_viewer_shape_picture(pv_viewer* v, double shape) { v->v.set_viewport(picture_view(v->v.viewport(), shape)); }

pv_scene* pv_scene_create(const pv_viewer* v, double shape, bool transparent, char** error) {
    if (!v || !(shape > 0)) return nullptr;
    return guarded(error, [&]() -> pv_scene* { return new pv_scene{freeze(v->v, shape, transparent)}; });
}
void pv_scene_free(pv_scene* s) { delete s; }

pv_file* pv_scene_export(const pv_scene* s, const pv_picture_options* o, pv_task* task, char** error) {
    if (!s || !o || o->format < PV_PICTURE_PNG || o->format > PV_PICTURE_SVG) return nullptr;
    return guarded(error, [&]() -> pv_file* {
        PictureOptions p;
        p.format = static_cast<PictureFormat>(o->format);
        p.ray = o->ray;
        p.width = o->width;
        p.height = o->height;
        p.millimetres = clamp(o->millimetres, 1, 5000);
        p.dots_per_inch = clamp(o->dots_per_inch, 1, 10000);
        return new pv_file{export_picture(s->s, p, task_of(task))};
    });
}
const uint8_t* pv_file_bytes(const pv_file* f) { return f ? reinterpret_cast<const uint8_t*>(f->content.data()) : nullptr; }
size_t pv_file_size(const pv_file* f) { return f ? f->content.size() : 0; }
void pv_file_free(pv_file* f) { delete f; }

}  // extern "C"
