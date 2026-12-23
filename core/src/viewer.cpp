#include "psiview/viewer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "psiview/elements.h"
#include "psiview/text.h"

namespace psiview {

namespace {

inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }
constexpr double kToBohr = 1.0 / kBohrInAngstrom;

double linear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }

void put(float* out, const Vec3& v) {
    out[0] = static_cast<float>(v.x);
    out[1] = static_cast<float>(v.y);
    out[2] = static_cast<float>(v.z);
}
void put(float* out, const Colour& c, double alpha = 1) {
    out[0] = c.r;
    out[1] = c.g;
    out[2] = c.b;
    out[3] = static_cast<float>(alpha);
}

void set_text(char* out, std::size_t size, const std::string& s) {
    std::size_t n = std::min(size - 1, s.size());
    // not in the middle of a character
    while (n > 0 && n < s.size() && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    std::memcpy(out, s.data(), n);
    std::memset(out + n, 0, size - n);
}

constexpr Colour kPicked{1.0f, 0.42f, 0.75f};     // PyMOL's and ΨLab's colour of picked atoms
constexpr Colour kDashes{1.0f, 0.80f, 0.10f};
constexpr Colour kArrows{1.0f, 0.58f, 0.0f};

}  // namespace

const std::vector<Palette>& palettes() {
    static const std::vector<Palette> list = {
        {"Blue and red", {0.18f, 0.45f, 0.95f}, {0.93f, 0.30f, 0.22f}},
        {"Blue and orange", {0.12f, 0.42f, 0.86f}, {0.98f, 0.58f, 0.08f}},
        {"Violet and green", {0.48f, 0.27f, 0.84f}, {0.22f, 0.70f, 0.36f}},
        {"Teal and rose", {0.04f, 0.62f, 0.64f}, {0.94f, 0.34f, 0.56f}},
        {"Gold and slate", {0.96f, 0.74f, 0.16f}, {0.38f, 0.46f, 0.62f}}};
    return list;
}

Viewer::Viewer() = default;

// ------------------------------------------------------------------------------------- the document

void Viewer::set_document(std::shared_ptr<const Document> d) {
    doc_ = std::move(d);
    sequence_ = mode_ = -1;
    position_ = 0;
    playing_ = false;
    selection_.clear();
    kept_.clear();
    hovered_ = -1;
    surface_.reset();
    slice_.reset();
    slice_place_.reset();
    slice_image_ = {};
    ++slice_version_;
    set_layers();
    base_ = doc_ ? doc_->positions : std::vector<Vec3>{};
    shown_ = base_;
    gliding_ = false;
    touched_ = fitted_ = false;
    reset_view(false);
    rebuild();
}

void Viewer::set_style(const Style& s) {
    const bool layers = s.surface != style_.surface || s.opacity != style_.opacity || s.palette != style_.palette || s.swap_colours != style_.swap_colours;
    const bool projection = s.perspective != style_.perspective;
    style_ = s;
    camera_.perspective = s.perspective;
    if (layers) set_layers();
    if (projection && !touched_) reset_view(false);
    rebuild();
}

bool Viewer::dark_background() const {
    switch (style_.background) {
        case Background::automatic: return style_.dark;
        case Background::white: return false;
        default: return true;
    }
}

// ------------------------------------------------------------------------------------- geometries

void Viewer::base_changed() {
    // short ways are glided, others jumped (a trajectory with atoms that cross the box)
    glide_from_ = shown_;
    double largest = 0;
    if (glide_from_.size() == base_.size())
        for (std::size_t i = 0; i < base_.size(); ++i) largest = std::max(largest, distance(glide_from_[i], base_[i]));
    gliding_ = glide_from_.size() == base_.size() && largest > 1e-9 && largest < 6 && base_.size() <= 20000;
    glide_begin_ = -1;
    if (!gliding_) shown_ = base_;
    rebuild();
}

void Viewer::show_molecule() {
    if (!doc_) return;
    sequence_ = mode_ = -1;
    playing_ = false;
    base_ = doc_->positions;
    base_changed();
}

void Viewer::show_frame(int sequence, double position, bool glide) {
    if (!doc_ || sequence < 0 || idx(sequence) >= doc_->sequences.size()) return;
    const std::vector<Frame>& f = doc_->sequences[idx(sequence)].frames;
    if (sequence != sequence_) playing_ = false;
    sequence_ = sequence;
    mode_ = -1;
    position_ = clamp(position, 0, static_cast<double>(f.size() - 1));
    const std::size_t k = std::min(static_cast<std::size_t>(position_), f.size() - 1), next = std::min(k + 1, f.size() - 1);
    const double t = position_ - static_cast<double>(k);
    base_ = f[k].positions;
    if (t > 0)
        for (std::size_t i = 0; i < base_.size(); ++i) base_[i] = lerp(base_[i], f[next].positions[i], t);
    if (glide) {
        base_changed();
    } else {
        gliding_ = false;
        shown_ = base_;
        rebuild();
    }
}

void Viewer::play_sequence(bool on) {
    if (!doc_ || sequence_ < 0) return;
    playing_ = on;
    hold_ = 0;
    const double end = static_cast<double>(doc_->sequences[idx(sequence_)].frames.size() - 1);
    if (on && position_ >= end) show_frame(sequence_, 0);
    changed();
}

void Viewer::show_mode(int mode) {
    if (!doc_) return;
    if (mode < 0 || idx(mode) >= doc_->vibrations.modes.size()) {
        show_molecule();
        return;
    }
    const bool first = mode_ < 0;
    sequence_ = -1;
    mode_ = mode;
    phase_ = 0;
    if (first) playing_ = true;
    base_ = doc_->vibrations.equilibrium;
    gliding_ = false;
    shown_ = base_;
    rebuild();
}

void Viewer::play_mode(bool on) {
    if (mode_ < 0) return;
    playing_ = on;
    if (!on) {
        phase_ = 0;
        shown_ = base_;
    }
    rebuild();
}

void Viewer::set_amplitude(double a) {
    amplitude_ = clamp(a, 0.1, 4);
    rebuild();
}

void Viewer::set_arrows(bool on) {
    arrows_ = on;
    rebuild();
}

namespace {

// Bohr per unit of the displacement: at amplitude 1 the atom that moves most moves by a quarter of the shortest
// bond (ΨLab).
double mode_scale(const Document& d, const NormalMode& m, double amplitude) {
    double largest = 0, shortest = 1e300;
    for (const Vec3& v : m.displacement) largest = std::max(largest, length(v));
    for (const Bond& b : d.bonds) shortest = std::min(shortest, distance(d.vibrations.equilibrium[idx(b.a)], d.vibrations.equilibrium[idx(b.b)]));
    if (shortest > 1e299) shortest = 1.8;
    return largest > 1e-9 ? 0.25 * amplitude * shortest / largest : 0;
}

}  // namespace

// ------------------------------------------------------------------------------------- surfaces

void Viewer::set_surface(std::shared_ptr<const Surface> s, double paint_range) {
    surface_ = std::move(s);
    paint_range_ = paint_range;
    set_layers();
    if (!touched_) reset_view(fitted_);
    changed();
}

void Viewer::set_paint_range(double r) {
    paint_range_ = r;
    set_layers();
    changed();
}

// Surfaces and slices belong to the geometry of their calculation: are the atoms there?
bool Viewer::at_calculation() const {
    if (!doc_ || mode_ >= 0 || shown_.size() != doc_->positions.size()) return false;
    for (std::size_t i = 0; i < shown_.size(); ++i)
        if (!(distance(shown_[i], doc_->positions[i]) < 0.02)) return false;
    return true;
}

void Viewer::set_layers() {
    layers_.clear();
    if (!surface_ || !at_calculation()) return;   // update() brings them back
    const Palette& p = palettes()[idx(std::max(0, std::min(style_.palette, static_cast<int>(palettes().size()) - 1)))];
    for (const bool negative : {false, true}) {
        const Mesh& m = negative ? surface_->negative : surface_->positive;
        if (m.empty()) continue;
        SurfaceLayer l;
        l.mesh = std::shared_ptr<const Mesh>(surface_, &m);
        l.version = ++layer_counter_;
        put(l.look.colour, negative != style_.swap_colours ? p.negative : p.positive, style_.surface == SurfaceLook::glass ? clamp(style_.opacity, 0.05, 1) : 1);
        l.look.style[0] = static_cast<float>(style_.surface == SurfaceLook::glass ? PV_SURFACE_GLASS : (style_.surface == SurfaceLook::solid ? PV_SURFACE_SOLID : PV_SURFACE_MESH));
        // about forty mesh lines across the surface
        Box box;
        for (std::size_t i = 0; i < m.positions.size(); i += 3) box.add({m.positions[i], m.positions[i + 1], m.positions[i + 2]});
        const Vec3 size = box.size();
        const double widest = std::max({size.x, size.y, size.z}) / 22;
        l.look.style[1] = static_cast<float>(widest < 0.15 ? 0.1 : (widest < 0.3 ? 0.2 : (widest < 0.65 ? 0.4 : (widest < 1.3 ? 0.8 : 1.6))));
        if (!m.values.empty()) {
            const double range = paint_range_ > 0 ? paint_range_ : 0.05;
            l.colours.resize(m.values.size() * 4);
            for (std::size_t i = 0; i < m.values.size(); ++i) {
                const Colour c = potential_colour(static_cast<double>(m.values[i]) / range);
                l.colours[4 * i] = static_cast<std::uint8_t>(c.r * 255 + 0.5f);
                l.colours[4 * i + 1] = static_cast<std::uint8_t>(c.g * 255 + 0.5f);
                l.colours[4 * i + 2] = static_cast<std::uint8_t>(c.b * 255 + 0.5f);
                l.colours[4 * i + 3] = 255;
            }
            l.look.style[2] = 1;
        }
        layers_.push_back(std::move(l));
    }
    changed();
}

void Viewer::set_slice(std::shared_ptr<const Slice> s, const SliceStyle& style) {
    slice_ = std::move(s);
    slice_style_ = style;
    slice_place_.reset();
    if (slice_) {
        slice_image_ = draw_slice(*slice_, slice_style_);
        if (at_calculation()) slice_place_ = slice_->plane;
    }
    ++slice_version_;
    changed();
}

void Viewer::clear_slice() {
    slice_.reset();
    slice_place_.reset();
    slice_image_ = {};
    ++slice_version_;
    changed();
}

SlicePlane Viewer::slice_plane(int choice, double offset) const {
    SlicePlane s;
    if (!doc_) return s;
    std::vector<Vec3> p;
    for (std::size_t i = 0; i < doc_->positions.size(); ++i)
        if (doc_->atoms[i].Z > 0) p.push_back(doc_->positions[i]);
    const Orientation o = principal_axes(p);
    s.centre = o.centre;
    if (choice == 3 && selection_.size() >= 3) {
        const Vec3 a = doc_->positions[idx(selection_[0])], b = doc_->positions[idx(selection_[1])], c = doc_->positions[idx(selection_[2])];
        const Vec3 n = cross(a - b, c - b);
        if (length(n) > 1e-6) {
            s.right = normalized(a - b);
            s.up = normalized(cross(n, a - b));
            // the centre of the molecule, dropped onto the plane
            s.centre -= normalized(n) * dot(s.centre - b, normalized(n));
        }
    } else {
        s.right = choice == 2 ? o.up : o.right;
        s.up = choice == 0 ? o.up : o.toward;
    }
    double r = 0;
    for (const Vec3& q : p) r = std::max(r, length(q - o.centre));
    s.half_width = r + 4;
    if (!doc_->orbitals.empty() && !doc_->orbitals.sets[0].hydrogenic.empty()) s.half_width = 30;
    s.centre += s.normal() * offset;
    return s;
}

std::string Viewer::plane_name(int choice) const {
    if (!doc_) return {};
    if (choice == 3) {
        if (selection_.size() < 3) return "Three picked atoms";
        return "Through " + doc_->atom_name(idx(selection_[0])) + ", " + doc_->atom_name(idx(selection_[1])) + ", " + doc_->atom_name(idx(selection_[2]));
    }
    if (doc_->positions.size() < 2) {
        static const char* const single[] = {"xy plane", "xz plane", "yz plane"};
        return single[choice];
    }
    static const char* const names[] = {"Principal axes 1, 2", "Principal axes 1, 3", "Principal axes 2, 3"};
    const SlicePlane s = slice_plane(choice, 0);
    std::size_t in = 0, atoms = 0;
    for (std::size_t i = 0; i < doc_->positions.size(); ++i) {
        if (doc_->atoms[i].Z == 0) continue;
        ++atoms;
        if (std::fabs(dot(doc_->positions[i] - s.centre, s.normal())) < 0.05) ++in;
    }
    return choice == 0 && in == atoms && atoms > 2 ? "Molecular plane" : names[choice];
}

void Viewer::face_slice() {
    if (!slice_place_) return;
    const SlicePlane& p = *slice_place_;
    ViewState s = camera_.state;
    s.rotation = Quat::from_axes(p.right, p.up, p.normal()).conjugate();
    s.target = p.centre;
    s.distance = std::max(2.0, p.half_width * 1.06 / std::tan(Camera::kFieldOfView / 2) * std::max(1.0, view_.free_height() / view_.free_width()));
    touched_ = true;
    camera_.go_to(s);
    changed();
}

// ------------------------------------------------------------------------------------- the camera

double Viewer::radius_of(int Z) const {
    double r = 0;
    switch (style_.representation) {
        case Representation::ball_and_stick: r = 0.24 * van_der_waals_radius(Z) * style_.atom_scale; break;
        case Representation::sticks: r = 0.20 * style_.bond_scale; break;
        case Representation::spheres: r = van_der_waals_radius(Z) * style_.atom_scale; break;
        case Representation::lines: r = 0.05 * style_.bond_scale; break;
        case Representation::hidden: r = 0; break;
    }
    return r * kToBohr;
}

std::vector<int> Viewer::visible_atoms() const {
    std::vector<int> out;
    if (!doc_ || style_.representation == Representation::hidden) return out;
    bool heavy = false;
    for (const Atom& a : doc_->atoms) heavy = heavy || a.Z > 1;
    for (std::size_t i = 0; i < doc_->atoms.size(); ++i)
        if (doc_->atoms[i].Z > 0 && (style_.hydrogens || !heavy || doc_->atoms[i].Z != 1)) out.push_back(static_cast<int>(i));
    return out;
}

ViewState Viewer::starting_view() const {
    std::vector<Vec3> points;
    std::vector<double> radii;
    Orientation o;
    if (doc_) {
        const auto add = [&](const std::vector<Vec3>& p) {
            for (std::size_t i = 0; i < p.size(); ++i) {
                if (doc_->atoms[i].Z == 0) continue;
                points.push_back(p[i]);
                radii.push_back(style_.representation == Representation::spheres ? radius_of(doc_->atoms[i].Z) : 0.24 * van_der_waals_radius(doc_->atoms[i].Z) * kToBohr);
            }
        };
        // every geometry of a sequence stays in the picture
        if (sequence_ >= 0) {
            const auto& frames = doc_->sequences[idx(sequence_)].frames;
            const std::size_t step = std::max<std::size_t>(1, frames.size() * base_.size() / 20000);
            for (std::size_t k = 0; k < frames.size(); k += step) add(frames[k].positions);
        } else {
            add(base_);
        }
        std::vector<Vec3> p;
        std::vector<Atom> a;
        for (std::size_t i = 0; i < base_.size(); ++i)
            if (doc_->atoms[i].Z > 0) {
                p.push_back(base_[i]);
                a.push_back(doc_->atoms[i]);
            }
        o = standard_orientation(p, a);
        const Orientation q = principal_axes(p);
        bool tilted = (!doc_->orbitals.empty() || !doc_->volumes.empty()) && mode_ < 0 && sequence_ < 0;
        if (mode_ >= 0 && q.planar) {
            // a mode that leaves the plane of the molecule
            double off = 0, all = 0;
            for (const Vec3& d : doc_->vibrations.modes[idx(mode_)].displacement) {
                off += dot(d, q.toward) * dot(d, q.toward);
                all += length2(d);
            }
            tilted = off > 0.3 * all;
        }
        if (tilted) {
            // as ΨLab's orbital viewer: a planar molecule from 30° above its plane, so that what is above and below shows
            const double t = 30 * kPi / 180;
            if (p.size() < 2) {   // an atom, with z up
                o.toward = normalized({1, -1.3, 0.6});
                o.right = normalized(cross({0, 0, 1}, o.toward));
                o.up = cross(o.toward, o.right);
            } else if (q.planar && p.size() > 2) {
                o.right = q.right;
                o.toward = -q.up * std::cos(t) + q.toward * std::sin(t);
                o.up = q.up * std::sin(t) + q.toward * std::cos(t);
            }
        }
    }
    double margin = 0.8;
    if (surface_ && mode_ < 0) {
        for (const Mesh* m : {&surface_->positive, &surface_->negative}) {
            const std::size_t step = std::max<std::size_t>(1, m->vertex_count() / 600);
            for (std::size_t i = 0; i < m->vertex_count(); i += step) {
                points.push_back({m->positions[3 * i], m->positions[3 * i + 1], m->positions[3 * i + 2]});
                radii.push_back(0);
            }
        }
        margin = 0.3;
    }
    if (points.size() == 1) margin = std::max(margin, 2.0);
    for (double& r : radii) r += margin;
    return camera_.fit(points, radii, o.right, o.up, o.toward, view_);
}

void Viewer::reset_view(bool animate) {
    touched_ = false;
    fitted_ = true;
    camera_.go_to(starting_view(), animate ? 0.45 : 0);
    changed();
}

void Viewer::look_along(int axis, bool from_behind) {
    Vec3 toward, up;
    toward[axis] = from_behind ? -1 : 1;
    up[axis == 2 ? 1 : 2] = 1;
    ViewState s = camera_.state;
    s.rotation = Quat::from_axes(cross(up, toward), up, toward).conjugate();
    touched_ = true;
    camera_.go_to(s);
    changed();
}

void Viewer::set_viewport(const Viewport& v) {
    if (v.width == view_.width && v.height == view_.height && v.left == view_.left && v.right == view_.right && v.top == view_.top && v.bottom == view_.bottom) return;
    // a panel that slides in or out moves the picture along; a view that was not touched is fitted again
    view_ = v;
    if (!touched_ && doc_) {
        const bool travelling = camera_.moving();
        if (!travelling) camera_.go_to(starting_view(), 0);
        else camera_.go_to(starting_view(), 0.3);
    }
    changed();
}

void Viewer::press(double x, double y) {
    px_ = x;
    py_ = y;
    last_move_ = -1;
    camera_.stop();
}

void Viewer::drag(double x, double y, double now) {
    if (x == px_ && y == py_) return;
    camera_.turn(px_, py_, x, y, view_);
    px_ = x;
    py_ = y;
    last_move_ = now;
    touched_ = true;
    changed();
}

void Viewer::drag_move(double x, double y) {
    camera_.move(x - px_, y - py_, view_);
    px_ = x;
    py_ = y;
    touched_ = true;
    changed();
}

void Viewer::drag_roll(double x, double y) {
    const double cx = view_.left + view_.free_width() / 2, cy = view_.top + view_.free_height() / 2;
    const double a = std::atan2(cy - py_, px_ - cx), b = std::atan2(cy - y, x - cx);
    double d = b - a;
    if (d > kPi) d -= 2 * kPi;
    if (d < -kPi) d += 2 * kPi;
    camera_.turn_about({0, 0, 1}, d);
    px_ = x;
    py_ = y;
    touched_ = true;
    changed();
}

void Viewer::release(double now) {
    if (last_move_ >= 0) camera_.release(std::max(1.0 / 120, now - last_move_));
    last_move_ = -1;
    changed();
}

void Viewer::zoom(double factor) {
    camera_.zoom(factor);
    touched_ = true;
    changed();
}

void Viewer::turn(double right, double down) {
    if (right != 0) camera_.turn_about({0, 1, 0}, right);
    if (down != 0) camera_.turn_about({1, 0, 0}, down);
    touched_ = true;
    changed();
}

// ------------------------------------------------------------------------------------- picking and measuring

int Viewer::atom_at(double x, double y) const {
    if (!doc_) return -1;
    const Ray ray = camera_.ray(x, y, view_);
    int best = -1;
    double nearest = 1e300;
    // a little more than the atom itself, at least six points
    const double least = 6 * camera_.scale(view_);
    for (int i : visible_atoms()) {
        const double r = std::max(1.1 * radius_of(doc_->atoms[idx(i)].Z), least);
        const Vec3 c = camera_.to_camera(shown_[idx(i)]) - ray.origin;
        const double t = dot(c, ray.direction), d2 = length2(c) - t * t;
        if (d2 > r * r || (camera_.perspective && t < 0)) continue;
        const double hit = t - std::sqrt(r * r - d2);
        if (hit < nearest) {
            nearest = hit;
            best = i;
        }
    }
    return best;
}

void Viewer::click(double x, double y) {
    const int i = atom_at(x, y);
    if (i < 0) {
        if (selection_.empty()) return;
        selection_.clear();
    } else if (const auto it = std::find(selection_.begin(), selection_.end(), i); it != selection_.end()) {
        selection_.erase(it);
    } else {
        if (selection_.size() >= 4) selection_.clear();   // a fifth atom starts again
        selection_.push_back(i);
    }
    rebuild();
}

void Viewer::hover(double x, double y) {
    const int i = atom_at(x, y);
    if (i == hovered_) return;
    hovered_ = i;
    rebuild();
}

void Viewer::select(std::vector<int> atoms) {
    selection_.clear();
    for (int i : atoms)
        if (doc_ && i >= 0 && idx(i) < doc_->atoms.size() && selection_.size() < 4 && std::find(selection_.begin(), selection_.end(), i) == selection_.end())
            selection_.push_back(i);
    rebuild();
}

std::string Viewer::measure(const std::vector<int>& a, bool names) const {
    if (!doc_ || a.empty()) return {};
    std::string name;
    for (int i : a) name += (name.empty() ? "" : "–") + doc_->atom_name(idx(i));
    const auto p = [&](std::size_t k) { return base_[idx(a[k])]; };
    const auto line = [&](const char* what, const std::string& value) { return names ? std::string(what) + " " + name + "  " + value : value; };
    switch (a.size()) {
        case 1: {
            const Vec3 r = p(0) * kBohrInAngstrom;
            return name + "  (" + pretty(r.x, 4) + ", " + pretty(r.y, 4) + ", " + pretty(r.z, 4) + ") Å" +
                   (has(doc_->atoms[idx(a[0])].charge) ? "  charge " + pretty(doc_->atoms[idx(a[0])].charge, 3) : "");
        }
        case 2: return line("Distance", pretty(measure_distance(p(0), p(1)), 4) + " Å");
        case 3: return line("Angle", pretty(measure_angle(p(0), p(1), p(2)), 2) + "°");
        default: {
            const auto t = measure_dihedral(p(0), p(1), p(2), p(3));
            return t ? line("Dihedral", pretty(*t, 2) + "°") : line("Dihedral", "undefined: three atoms in a line");
        }
    }
}

std::string Viewer::measurement() const { return measure(selection_, true); }

void Viewer::keep_measurement() {
    if (selection_.size() < 2) return;
    if (std::find(kept_.begin(), kept_.end(), selection_) == kept_.end()) kept_.push_back(selection_);
    selection_.clear();
    rebuild();
}

void Viewer::clear_measurements() {
    kept_.clear();
    selection_.clear();
    rebuild();
}

// ------------------------------------------------------------------------------------- time

bool Viewer::advance(double now) {
    const double dt = last_ < 0 ? 0 : clamp(now - last_, 0, 0.1);
    last_ = now;
    bool moving = camera_.advance(now);
    if (turning_ && last_move_ < 0) {
        camera_.turn_about({0, 1, 0}, 0.4 * dt);
        moving = true;
    }
    if (gliding_) {
        if (glide_begin_ < 0) glide_begin_ = now;
        const double t = smoothstep((now - glide_begin_) / 0.3);
        for (std::size_t i = 0; i < base_.size(); ++i) shown_[i] = lerp(glide_from_[i], base_[i], t);
        if (t >= 1) gliding_ = false;
        stale_ = true;
        moving = true;
    }
    if (playing_ && sequence_ >= 0) {
        const double end = static_cast<double>(doc_->sequences[idx(sequence_)].frames.size() - 1);
        if (position_ >= end) {
            hold_ += dt;   // the last geometry stays for a moment, then from the start
            if (hold_ > 1.2) {
                hold_ = 0;
                show_frame(sequence_, 0, false);
            }
        } else {
            show_frame(sequence_, std::min(end, position_ + speed_ * dt), false);
        }
        moving = true;
    }
    if (mode_ >= 0 && playing_) {
        const NormalMode& m = doc_->vibrations.modes[idx(mode_)];
        // two seconds for a vibration at 1600 cm⁻¹, others in proportion within limits (ΨLab)
        const double period = clamp(2 * 1600 / std::max(std::fabs(m.wavenumber), 1.0), 0.6, 2.4);
        phase_ = std::fmod(phase_ + 2 * kPi * dt / period, 2 * kPi);
        const double f = mode_scale(*doc_, m, amplitude_) * std::sin(phase_);
        for (std::size_t i = 0; i < base_.size(); ++i) shown_[i] = base_[i] + m.displacement[i] * f;
        stale_ = true;
        moving = true;
    }
    if (moving) changed();
    return moving;
}

// ------------------------------------------------------------------------------------- the drawing

void Viewer::add_bar(const Vec3& a, const Vec3& b, double radius, const Colour& ca, const Colour& cb, float tag, float glow) {
    if (distance(a, b) < 1e-6) return;
    pv_cylinder c{};
    put(c.a, a);
    put(c.b, b);
    c.radius = static_cast<float>(radius);
    c.tag = tag;
    c.glow = glow;
    put(c.colour_a, ca);
    put(c.colour_b, cb);
    cylinders_.push_back(c);
}

void Viewer::add_dashes(const Vec3& a, const Vec3& b) {
    const double l = distance(a, b);
    if (l < 1e-3) return;
    const Vec3 u = (b - a) / l;
    const int n = std::max(2, static_cast<int>(std::lround(l / 0.36)));
    const double period = l / (n - 0.4), dash = 0.6 * period;
    for (int k = 0; k < n && n < 2000; ++k) add_bar(a + u * (k * period), a + u * std::min(l, k * period + dash), 0.05, kDashes, kDashes, -1, 0.85f);
}

void Viewer::add_arrow(const Vec3& from, const Vec3& to) {
    const double l = distance(from, to);
    if (l < 1e-3) return;
    const Vec3 u = (to - from) / l, e1 = perpendicular(u), e2 = cross(u, e1);
    const double shaft = 0.075, head = std::min(0.5 * l, 0.5), wide = 0.2;
    add_bar(from, to - u * (0.9 * head), shaft, kArrows, kArrows, -2);
    const Vec3 base = to - u * head;
    const int n = 20;
    const auto vertex = [&](const Vec3& p, const Vec3& normal) {
        pv_vertex v{};
        put(v.position, p);
        put(v.normal, normal);
        put(v.colour, kArrows);
        v.tag = -2;
        vertices_.push_back(v);
    };
    for (int k = 0; k < n; ++k) {
        const double s = 2 * kPi * k / n, t = 2 * kPi * (k + 1) / n;
        const Vec3 a = e1 * std::cos(s) + e2 * std::sin(s), b = e1 * std::cos(t) + e2 * std::sin(t), m = normalized(a + b);
        const auto side = [&](const Vec3& d) { return normalized(d * head + u * wide); };
        vertex(to, side(m));
        vertex(base + a * wide, side(a));
        vertex(base + b * wide, side(b));
        vertex(base, -u);
        vertex(base + b * wide, -u);
        vertex(base + a * wide, -u);
    }
}

void Viewer::update() {
    if (!stale_) return;
    stale_ = false;
    ++geometry_version_;
    spheres_.clear();
    cylinders_.clear();
    vertices_.clear();
    halos_.clear();
    sphere_atoms_.clear();
    cylinder_bonds_.clear();
    if (!doc_) return;
    const std::vector<int> atoms = visible_atoms();
    sphere_atoms_ = atoms;
    std::vector<char> visible(doc_->atoms.size(), 0);
    for (int i : atoms) visible[idx(i)] = 1;
    const bool sticks = style_.representation == Representation::sticks, lines = style_.representation == Representation::lines;
    const float n = static_cast<float>(doc_->atoms.size());
    for (int i : atoms) {
        const int Z = doc_->atoms[idx(i)].Z;
        pv_sphere s{};
        put(s.centre, shown_[idx(i)]);
        s.radius = static_cast<float>(radius_of(Z));
        put(s.colour, element_colour(Z));
        s.tag = sticks || lines ? 1.0f : static_cast<float>(i + 1);
        spheres_.push_back(s);
    }
    // ---- bonds
    if (style_.representation == Representation::ball_and_stick || sticks || lines) {
        std::vector<Vec3> around(doc_->atoms.size());       // the sum of the unit vectors to the neighbours
        const bool orders = style_.multiple_bonds && !sticks;
        if (orders)
            for (const Bond& b : doc_->bonds) {
                const Vec3 u = normalized(shown_[idx(b.b)] - shown_[idx(b.a)]);
                around[idx(b.a)] += u;
                around[idx(b.b)] -= u;
            }
        const Vec3 view = camera_.state.rotation.conjugate().rotate({0, 0, 1});
        const double full = (sticks ? 0.20 : (lines ? 0.035 : 0.11)) * style_.bond_scale * kToBohr;
        for (std::size_t k = 0; k < doc_->bonds.size(); ++k) {
            cylinder_bonds_.resize(cylinders_.size(), static_cast<int>(k) - 1);   // the bars of the bond before
            const Bond& bond = doc_->bonds[k];
            if (!visible[idx(bond.a)] || !visible[idx(bond.b)]) continue;
            const Vec3 a = shown_[idx(bond.a)], b = shown_[idx(bond.b)];
            const Colour ca = element_colour(doc_->atoms[idx(bond.a)].Z), cb = element_colour(doc_->atoms[idx(bond.b)].Z);
            const float tag = sticks || lines ? 1.0f : n + static_cast<float>(k) + 1;
            if (!orders || bond.order == 1) {
                add_bar(a, b, full, ca, cb, tag);
                continue;
            }
            // the other bars lie in the plane of the neighbours, on the inner side of a ring
            const Vec3 u = normalized(b - a);
            Vec3 side = around[idx(bond.a)] - u + around[idx(bond.b)] + u;
            side -= u * dot(side, u);
            bool inner = length(side) > 0.15;
            if (!inner) {
                // a linear or a symmetric surrounding: the plane of any neighbour, else across the line of sight
                side = {};
                for (const Bond& o : doc_->bonds) {
                    for (int end : {bond.a, bond.b}) {
                        if (o.a != end && o.b != end) continue;
                        const int other = o.a == end ? o.b : o.a;
                        if (other == bond.a || other == bond.b) continue;
                        const Vec3 w = shown_[idx(other)] - shown_[idx(end)], v = w - u * dot(w, u);
                        if (length(v) > 0.2 * length(w)) side = v;
                    }
                }
                if (length(side) < 1e-3) side = cross(view, u);
                if (length(side) < 1e-3) side = perpendicular(u);
            }
            side = normalized(side);
            const double thin = lines ? full : 0.58 * full, gap = lines ? 3.2 * full : 1.05 * full;
            if (bond.order == 2) {
                add_bar(a - side * gap, b - side * gap, thin, ca, cb, tag);
                add_bar(a + side * gap, b + side * gap, thin, ca, cb, tag);
            } else if (bond.order == 3) {
                add_bar(a, b, 0.8 * thin, ca, cb, tag);
                add_bar(a - side * 1.5 * gap, b - side * 1.5 * gap, 0.8 * thin, ca, cb, tag);
                add_bar(a + side * 1.5 * gap, b + side * 1.5 * gap, 0.8 * thin, ca, cb, tag);
            } else {
                // aromatic: a whole bond and a dashed one inside the ring
                add_bar(a, b, 0.85 * full, ca, cb, tag);
                const Vec3 offset = side * (lines ? 5 * full : 2.1 * full), d = b - a;
                const int dashes = 4;
                for (int s = 0; s < dashes; ++s) {
                    const double t0 = 0.16 + 0.68 * (s + 0.14) / dashes, t1 = 0.16 + 0.68 * (s + 0.86) / dashes;
                    const Colour& c = 0.5 * (t0 + t1) < 0.5 ? ca : cb;
                    add_bar(a + offset + d * t0, a + offset + d * t1, 0.8 * thin, c, c, tag);
                }
            }
        }
    }
    cylinder_bonds_.resize(cylinders_.size(), static_cast<int>(doc_->bonds.size()) - 1);
    // ---- the arrows of a normal mode, to the turning points
    if (mode_ >= 0 && arrows_) {
        const NormalMode& m = doc_->vibrations.modes[idx(mode_)];
        const double f = mode_scale(*doc_, m, amplitude_);
        for (int i : atoms) {
            const Vec3 d = m.displacement[idx(i)] * f;
            const double l = length(d);
            if (l < 0.04) continue;
            const Vec3 u = d / l, start = base_[idx(i)] + u * (0.9 * radius_of(doc_->atoms[idx(i)].Z));
            add_arrow(start, start + u * std::max(1.6 * l, 0.45));
        }
    }
    cylinder_bonds_.resize(cylinders_.size(), -2);
    // ---- picked atoms and measurements
    const auto halo = [&](int i, const Colour& c, double alpha) {
        if (idx(i) >= shown_.size()) return;
        pv_sphere s{};
        put(s.centre, shown_[idx(i)]);
        s.radius = static_cast<float>(radius_of(doc_->atoms[idx(i)].Z) * 1.16 + 0.12);
        put(s.colour, c, alpha);
        halos_.push_back(s);
    };
    for (int i : selection_) halo(i, kPicked, 0.42);
    if (hovered_ >= 0 && std::find(selection_.begin(), selection_.end(), hovered_) == selection_.end()) halo(hovered_, dark_background() ? Colour{1, 1, 1} : Colour{0.35f, 0.45f, 0.75f}, 0.24);
    const auto dashes = [&](const std::vector<int>& a) {
        for (std::size_t k = 1; k < a.size(); ++k) add_dashes(shown_[idx(a[k - 1])], shown_[idx(a[k])]);
    };
    dashes(selection_);
    for (const auto& m : kept_) dashes(m);
    cylinder_bonds_.resize(cylinders_.size(), -1);
    // ---- surface and slice only where they were calculated
    const bool there = at_calculation();
    if (there && layers_.empty() && surface_) set_layers();
    if (!there) layers_.clear();
    if (slice_ && there != slice_place_.has_value()) {
        if (there) slice_place_ = slice_->plane;
        else slice_place_.reset();
        ++slice_version_;
    }
}

void Viewer::bounds(Vec3& centre, double& radius) const {
    Box box;
    if (doc_)
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            if (doc_->atoms[i].Z == 0) continue;
            const double r = radius_of(doc_->atoms[i].Z) + 0.5;
            box.add(shown_[i] - Vec3{r, r, r});
            box.add(shown_[i] + Vec3{r, r, r});
        }
    for (const SurfaceLayer& l : layers_) {
        const auto& p = l.mesh->positions;
        for (std::size_t i = 0; i < p.size(); i += 3) box.add({p[i], p[i + 1], p[i + 2]});
    }
    if (slice_place_)
        for (int a : {-1, 1})
            for (int b : {-1, 1}) box.add(slice_place_->centre + (slice_place_->right * a + slice_place_->up * b) * slice_place_->half_width);
    if (box.empty()) {
        centre = {};
        radius = 5;
        return;
    }
    centre = box.centre();
    radius = 0.5 * length(box.size()) + 0.5;
}

std::vector<pv_label> Viewer::labels() const {
    std::vector<pv_label> out;
    if (!doc_ || shown_.empty()) return out;
    const bool dark = dark_background();
    const std::vector<int> atoms = visible_atoms();
    // hidden behind another atom?
    std::vector<Vec3> centre;
    std::vector<double> size;
    for (int i : atoms) {
        centre.push_back(camera_.to_camera(shown_[idx(i)]));
        size.push_back(radius_of(doc_->atoms[idx(i)].Z));
    }
    const bool test = atoms.size() <= 1500;
    const auto covered = [&](const Vec3& p, int self, int other) {
        if (!test) return false;
        const Vec3 eye = camera_.perspective ? Vec3{} : Vec3{p.x, p.y, 0};
        const Vec3 d = p - eye;
        const double l = length(d);
        const Vec3 u = d / std::max(l, 1e-9);
        for (std::size_t k = 0; k < atoms.size(); ++k) {
            if (atoms[k] == self || atoms[k] == other) continue;
            const Vec3 c = centre[k] - eye;
            const double t = dot(c, u);
            if (t > 0 && t < l && length2(c) - t * t < 0.9 * size[k] * size[k]) return true;
        }
        return false;
    };
    const auto add = [&](const Vec3& world, const std::string& text, int kind, double letters, const Colour& colour, float opacity) -> pv_label* {
        double x, y;
        if (!camera_.project(world, view_, x, y) || x < -50 || y < -50 || x > view_.width + 50 || y > view_.height + 50) return nullptr;
        pv_label l{};
        set_text(l.text, sizeof l.text, text);
        l.x = static_cast<float>(x);
        l.y = static_cast<float>(y);
        l.size = static_cast<float>(letters);
        l.opacity = opacity;
        l.kind = kind;
        l.dark = dark;
        put(l.colour, colour);
        out.push_back(l);
        return &out.back();
    };
    const Colour ink = dark ? Colour{0.96f, 0.96f, 0.97f} : Colour{0.08f, 0.08f, 0.1f};
    if (style_.bond_lengths && mode_ < 0 && doc_->bonds.size() <= 400) {
        Vec3 middle;
        for (const Vec3& p : shown_) middle += p / static_cast<double>(shown_.size());
        const std::vector<char> visible = [&] {
            std::vector<char> v(doc_->atoms.size(), 0);
            for (int i : atoms) v[idx(i)] = 1;
            return v;
        }();
        for (const Bond& b : doc_->bonds) {
            if (!visible[idx(b.a)] || !visible[idx(b.b)]) continue;
            const Vec3 p = shown_[idx(b.a)], q = shown_[idx(b.b)], m = (p + q) / 2, u = normalized(q - p);
            // beside the bond, away from the centre of the molecule
            Vec3 side = m - middle;
            side -= u * dot(side, u);
            const Vec3 at = length(side) > 0.05 ? m + normalized(side) * 0.55 : m;
            if (covered(camera_.to_camera(at), b.a, b.b)) continue;
            add(at, pretty(distance(p, q) * kBohrInAngstrom, 4) + " Å", PV_LABEL_PLATE, 11.5, ink, 1);
        }
    }
    if (style_.labels != LabelKind::none) {
        for (std::size_t k = 0; k < atoms.size(); ++k) {
            const std::size_t i = idx(atoms[k]);
            const Vec3 front = centre[k] + normalized(camera_.perspective ? -centre[k] : Vec3{0, 0, 1}) * size[k];
            if (covered(front, atoms[k], -1)) continue;
            const Atom& a = doc_->atoms[i];
            std::string text = element_symbol(a.Z);
            if (style_.labels == LabelKind::charges) {
                if (!has(a.charge)) continue;
                text = (a.charge > 0 ? "+" : "") + pretty(a.charge, 2);
            }
            // as large as the atom allows
            const double points = size[k] / camera_.scale(view_) * (camera_.perspective ? camera_.state.distance / std::max(-centre[k].z, 1.0) : 1);
            pv_label* l = add(shown_[i], text, style_.labels == LabelKind::charges ? PV_LABEL_PLATE : PV_LABEL_ATOM, clamp(0.66 * points, 9.5, 22), element_colour(a.Z), 1);
            if (l && style_.labels == LabelKind::numbered) set_text(l->subscript, sizeof l->subscript, std::to_string(i + 1));
        }
    }
    const auto measured = [&](const std::vector<int>& a) {
        if (a.size() < 2) return;
        const auto p = [&](std::size_t k) { return shown_[idx(a[k])]; };
        const Vec3 at = a.size() == 3 ? p(1) + normalized(normalized(p(0) - p(1)) + normalized(p(2) - p(1)), {0, 1, 0}) * 0.9 : (a.size() == 4 ? (p(1) + p(2)) / 2 : (p(0) + p(1)) / 2);
        const std::string s = measure(a, false);
        if (s.size() < 24) add(at, s, PV_LABEL_PLATE, 12.5, kDashes, 1);
    };
    measured(selection_);
    for (const auto& m : kept_) measured(m);
    if (style_.axes) {
        static const char* const names[] = {"x", "y", "z"};
        static const Colour colours[] = {{0.92f, 0.26f, 0.24f}, {0.20f, 0.68f, 0.30f}, {0.25f, 0.47f, 0.95f}};
        const double ox = view_.left + 52, oy = view_.height - view_.bottom - 52;
        for (int k = 0; k < 3; ++k) {
            Vec3 e;
            e[k] = 1;
            const Vec3 r = camera_.state.rotation.rotate(e);
            pv_label l{};
            set_text(l.text, sizeof l.text, names[k]);
            l.x = static_cast<float>(ox + 44 * r.x);
            l.y = static_cast<float>(oy - 44 * r.y);
            l.size = 12;
            l.opacity = static_cast<float>(0.75 + 0.25 * r.z);
            l.kind = PV_LABEL_PLAIN;
            l.dark = dark;
            put(l.colour, colours[k]);
            out.push_back(l);
        }
    }
    return out;
}

std::vector<pv_line> Viewer::lines() const {
    std::vector<pv_line> out;
    if (!style_.axes || !doc_) return out;
    static const Colour colours[] = {{0.92f, 0.26f, 0.24f}, {0.20f, 0.68f, 0.30f}, {0.25f, 0.47f, 0.95f}};
    const double ox = view_.left + 52, oy = view_.height - view_.bottom - 52;
    std::vector<std::pair<double, pv_line>> list;
    for (int k = 0; k < 3; ++k) {
        Vec3 e;
        e[k] = 1;
        const Vec3 r = camera_.state.rotation.rotate(e);
        pv_line l{};
        l.x0 = static_cast<float>(ox);
        l.y0 = static_cast<float>(oy);
        l.x1 = static_cast<float>(ox + 33 * r.x);
        l.y1 = static_cast<float>(oy - 33 * r.y);
        l.width = static_cast<float>(3 + 0.8 * r.z);
        put(l.colour, colours[k], 0.8 + 0.2 * r.z);
        list.emplace_back(r.z, l);
    }
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [z, l] : list) out.push_back(l);
    return out;
}

pv_uniforms Viewer::uniforms(double w, double h, bool zero_to_one, int picture, bool transparent) const {
    pv_uniforms u{};
    Vec3 centre;
    double radius;
    bounds(centre, radius);
    const double depth = -camera_.to_camera(centre).z;
    const double far = std::max(depth + 1.05 * radius, 1.0), near = std::max({depth - 1.05 * radius, 0.02 * far, 0.05});
    // Halton's sequence: points spread evenly over the pixel
    const auto halton = [](int i, int base) {
        double f = 1, r = 0;
        for (++i; i > 0; i /= base) r += (f /= base) * (i % base);
        return r - 0.5;
    };
    const double jx = picture > 0 ? halton(picture, 2) : 0, jy = picture > 0 ? halton(picture, 3) : 0;
    const Mat4 view = camera_.view_matrix(), projection = camera_.projection_matrix(view_, near, far, zero_to_one, jx, jy, w, h);
    std::memcpy(u.view, view.m.data(), sizeof u.view);
    std::memcpy(u.projection, projection.m.data(), sizeof u.projection);
    // the inverse of a projection without rotation
    Mat4 inv;
    inv.m.fill(0);
    const double a = projection.at(0, 0), b = projection.at(1, 1), c = projection.at(2, 2), d = projection.at(2, 3);
    inv.at(0, 0) = static_cast<float>(1 / a);
    inv.at(1, 1) = static_cast<float>(1 / b);
    if (camera_.perspective) {
        inv.at(0, 3) = static_cast<float>(projection.at(0, 2) / a);
        inv.at(1, 3) = static_cast<float>(projection.at(1, 2) / b);
        inv.at(2, 3) = -1;
        inv.at(3, 2) = static_cast<float>(1 / d);
        inv.at(3, 3) = static_cast<float>(c / d);
    } else {
        inv.at(0, 3) = static_cast<float>(-projection.at(0, 3) / a);
        inv.at(1, 3) = static_cast<float>(-projection.at(1, 3) / b);
        inv.at(2, 2) = static_cast<float>(1 / c);
        inv.at(2, 3) = static_cast<float>(-d / c);
        inv.at(3, 3) = 1;
    }
    std::memcpy(u.inverse_projection, inv.m.data(), sizeof u.inverse_projection);

    struct Tone {
        double r, g, b;
    };
    Tone top{1, 1, 1}, bottom{1, 1, 1};
    switch (style_.background) {
        case Background::automatic:
            top = style_.dark ? Tone{0.135, 0.140, 0.165} : Tone{0.985, 0.988, 0.996};
            bottom = style_.dark ? Tone{0.060, 0.062, 0.078} : Tone{0.885, 0.900, 0.930};
            break;
        case Background::white: break;
        case Background::black: top = bottom = {0, 0, 0}; break;
        case Background::studio:
            top = {0.075, 0.090, 0.245};
            bottom = {0.215, 0.090, 0.350};
            break;
    }
    const auto background = [&](float* out, const Tone& t) {
        out[0] = static_cast<float>(linear(t.r));
        out[1] = static_cast<float>(linear(t.g));
        out[2] = static_cast<float>(linear(t.b));
        out[3] = transparent ? 0.0f : 1.0f;
    };
    background(u.background_top, top);
    background(u.background_bottom, bottom);
    const auto light = [](float* out, const Vec3& direction, double intensity) {
        put(out, normalized(direction));
        out[3] = static_cast<float>(intensity);
    };
    light(u.key_light, {-0.45, 0.62, 0.72}, 0.86);
    light(u.fill_light, {0.70, -0.20, 0.60}, 0.24);
    light(u.rim_light, {0.25, 0.60, -0.75}, 0.30);
    u.ambient[0] = 0.40f;
    u.ambient[1] = 0.24f;
    u.ambient[2] = 0.30f;
    u.ambient[3] = 70.0f;
    // from just in front of the middle to well behind it: what is farthest is about half faded (ΨLab, PyMOL)
    const bool fog = style_.depth_cue && !transparent;
    u.fog[0] = static_cast<float>(depth - 0.25 * radius);
    u.fog[1] = static_cast<float>(depth + 2.0 * radius);
    u.fog[2] = fog ? 1.0f : 0.0f;
    u.fog[3] = camera_.perspective ? 1.0f : 0.0f;
    u.viewport[0] = static_cast<float>(w);
    u.viewport[1] = static_cast<float>(h);
    u.viewport[2] = static_cast<float>(1 / w);
    u.viewport[3] = static_cast<float>(1 / h);
    u.options[0] = style_.occlusion ? 1.0f : 0.0f;
    u.options[1] = style_.outlines ? 1.0f : 0.0f;
    u.options[2] = static_cast<float>(w / std::max(view_.width, 1.0));
    u.options[3] = static_cast<float>(picture);
    u.occlusion[0] = static_cast<float>(clamp(0.22 * radius, 1.0, 3.2));
    u.occlusion[1] = 0.03f;
    return u;
}

}  // namespace psiview
