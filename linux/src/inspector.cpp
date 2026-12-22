// The panel on the right: the surface, the slice, how the molecule and the space around it are drawn.
#include <algorithm>
#include <cmath>

#include "psiview/text.h"
#include "window.h"

using namespace psiview;

namespace {

inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }

// A swatch with the two colours of a palette
GtkWidget* swatch(const Palette& p) {
    GtkWidget* a = gtk_drawing_area_new();
    gtk_widget_set_size_request(a, 30, 16);
    gtk_drawing_area_set_draw_func(
        GTK_DRAWING_AREA(a),
        [](GtkDrawingArea*, cairo_t* cr, int w, int h, gpointer data) {
            const Palette& q = *static_cast<const Palette*>(data);
            const double r = std::min(0.5 * h, 0.29 * w);
            for (int side = 0; side < 2; ++side) {
                const Colour& c = side ? q.negative : q.positive;
                cairo_set_source_rgb(cr, static_cast<double>(c.r), static_cast<double>(c.g), static_cast<double>(c.b));
                cairo_arc(cr, side ? w - r : r, 0.5 * h, r - 1, 0, 2 * G_PI);
                cairo_fill(cr);
            }
        },
        const_cast<Palette*>(&p), nullptr);
    return a;
}

}  // namespace

void Window::build_inspector() {
    // ---- the surface
    level_slider_ = std::make_unique<ui::Slider>(-3, 0, -1.3, [this](double x) { level_moved(x); });
    ui::name(level_slider_->widget(), "Isovalue");
    level_entry_ = gtk_entry_new();
    gtk_widget_add_css_class(level_entry_, "level-entry");
    gtk_widget_add_css_class(level_entry_, "numeric");
    gtk_editable_set_width_chars(GTK_EDITABLE(level_entry_), 7);
    gtk_editable_set_max_width_chars(GTK_EDITABLE(level_entry_), 7);
    gtk_editable_set_alignment(GTK_EDITABLE(level_entry_), 1);
    ui::name(level_entry_, "Isovalue");
    ui::on(level_entry_, "activate", [this] {
        double x;
        const std::string s = replace_all(gtk_editable_get_text(GTK_EDITABLE(level_entry_)), ",", ".");   // both decimal signs
        if (to_number(trim(s), x) && x > 0) {
            if (choice_ && choice_->kind == FieldKind::orbital) kept_level_ = x;
            set_level(x);
            compute_surface(false);
            if (slice_on_) compute_slice();
        } else {
            set_level(level_);
        }
        gtk_widget_grab_focus(view_);
    });
    spinner_ = gtk_spinner_new();
    GtkWidget* title = ui::text("Isovalue");
    gtk_widget_set_hexpand(title, TRUE);
    GtkWidget* level = ui::column(0, {ui::line(8, {title, spinner_, level_entry_}), level_slider_->widget()});
    gtk_widget_add_css_class(level, "cell");
    // by what it encloses
    GtkWidget* enclose = ui::line(0);
    gtk_widget_add_css_class(enclose, "shares");
    for (const double share : {0.5, 0.8, 0.9, 0.95}) {
        GtkWidget* b = gtk_button_new_with_label((pretty(100 * share, 0) + " %").c_str());
        for (const char* c : {"flat", "small-text"}) gtk_widget_add_css_class(b, c);
        gtk_widget_set_hexpand(b, TRUE);
        gtk_widget_set_tooltip_text(b, "The surface that encloses this share of the density");
        ui::on(b, "clicked", [this, share] {
            if (!field_) return;
            const double l = field_->survey.level_for(share);
            if (!has(l) || !(l > 0)) return;
            if (choice_ && choice_->kind == FieldKind::orbital) kept_level_ = 0;
            set_level(l);
            compute_surface(false);
            if (slice_on_) compute_slice();
        });
        gtk_box_append(GTK_BOX(enclose), b);
    }
    surface_text_ = ui::wrapped("", {"note", "numeric"});
    GtkWidget* info = ui::column(4, {surface_text_, ui::text("Choose what it encloses", {"note"}), enclose});
    gtk_widget_add_css_class(info, "cell");
    look_ = std::make_unique<ui::Capsule>(
        std::vector<std::string>{"Glass", "Solid", "Mesh"},
        [this](int k) {
            app_.style.surface = static_cast<SurfaceLook>(k);
            gtk_widget_set_visible(opacity_row_, k == 0);
            style_changed();
        },
        true);
    GtkWidget* looks = ui::column(0, {look_->widget()});
    gtk_widget_add_css_class(looks, "cell");
    opacity_ = std::make_unique<ui::Slider>(0.1, 1, 0.5, [this](double x) {
        app_.style.opacity = x;
        style_changed();
    });
    opacity_row_ = ui::row("Opacity", opacity_->widget());
    GtkWidget* colours = ui::line(1);
    for (std::size_t k = 0; k < palettes().size(); ++k) {
        GtkWidget* b = gtk_toggle_button_new();
        gtk_button_set_child(GTK_BUTTON(b), swatch(palettes()[k]));
        for (const char* c : {"flat", "palette"}) gtk_widget_add_css_class(b, c);
        gtk_widget_set_tooltip_text(b, palettes()[k].name);
        ui::name(b, palettes()[k].name);
        if (k) gtk_toggle_button_set_group(GTK_TOGGLE_BUTTON(b), GTK_TOGGLE_BUTTON(palette_buttons_[0]));
        palette_buttons_.push_back(b);
        ui::on(b, "toggled", [this, b, k] {
            if (syncing_ || !gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b))) return;
            app_.style.palette = static_cast<int>(k);
            style_changed();
        });
        gtk_box_append(GTK_BOX(colours), b);
    }
    GtkWidget* swap = ui::icon_button("object-flip-horizontal-symbolic", "Exchange the colours: the sign of an orbital is arbitrary", [this] {
        app_.style.swap_colours = !app_.style.swap_colours;
        style_changed();
    });
    gtk_widget_set_halign(swap, GTK_ALIGN_END);
    gtk_widget_set_hexpand(swap, TRUE);
    gtk_box_append(GTK_BOX(colours), swap);
    palette_row_ = ui::column(0, {colours});
    gtk_widget_add_css_class(palette_row_, "row-line");
    paint_slider_ = std::make_unique<ui::Slider>(std::log10(0.005), std::log10(0.3), std::log10(0.05), [this](double x) {
        paint_range_ = std::pow(10, x);
        viewer_.set_paint_range(paint_range_);
        update_surface_text();
        request();
    });
    ui::name(paint_slider_->widget(), "Range of the colours");
    paint_text_ = ui::text("", {"note", "numeric"});
    GtkWidget* scale = gtk_drawing_area_new();
    gtk_widget_set_size_request(scale, -1, 10);
    gtk_drawing_area_set_draw_func(
        GTK_DRAWING_AREA(scale),
        [](GtkDrawingArea*, cairo_t* cr, int w, int h, gpointer) {
            for (int x = 0; x < w; ++x) {
                const Colour c = potential_colour(2.0 * x / std::max(1, w - 1) - 1);
                cairo_set_source_rgb(cr, static_cast<double>(c.r), static_cast<double>(c.g), static_cast<double>(c.b));
                cairo_rectangle(cr, x, 0, 1.2, h);
                cairo_fill(cr);
            }
        },
        nullptr, nullptr);
    paint_row_ = ui::column(3, {ui::text("Potential on the surface"), scale, paint_text_, paint_slider_->widget()});
    gtk_widget_add_css_class(paint_row_, "cell");
    surface_group_ = ui::group("Surface", {level, info, looks, opacity_row_, palette_row_, paint_row_});

    // ---- the slice
    slice_switch_ = std::make_unique<ui::Switch>(false, [this](bool on) {
        slice_on_ = on;
        gtk_widget_set_visible(slice_rows_, on);
        if (on) {
            compute_slice();
        } else {
            slice_work_.cancel();
            viewer_.clear_slice();
        }
        request();
    });
    slice_plane_ = std::make_unique<ui::Choice>(std::vector<std::string>{"1", "2", "3", "4"}, 0, [this](int k) {
        slice_choice_ = k;
        compute_slice();
    });
    slice_slider_ = std::make_unique<ui::Slider>(-6, 6, 0, [this](double x) {
        slice_offset_ = std::fabs(x) < 0.12 ? 0 : x;   // comes to rest in the middle
        compute_slice();
    });
    GtkWidget* face = gtk_button_new_with_label("Look at It Face On");
    for (const char* c : {"flat"}) gtk_widget_add_css_class(face, c);
    ui::on(face, "clicked", [this] {
        viewer_.face_slice();
        request();
    });
    slice_note_ = ui::wrapped("", {"note", "cell"});
    slice_rows_ = ui::column(0, {ui::row("Plane", slice_plane_->widget()), ui::row("Offset", slice_slider_->widget()), slice_note_, face});
    gtk_widget_set_visible(slice_rows_, FALSE);
    slice_group_ = ui::group("Slice", {ui::row("Contours in a plane", slice_switch_->widget()), slice_rows_});

    // ---- the molecule
    representation_choice_ = std::make_unique<ui::Choice>(std::vector<std::string>{"Ball and stick", "Sticks", "Spheres", "Lines", "Hidden"}, 0, [this](int k) {
        app_.style.representation = static_cast<Representation>(k);
        style_changed();
        if (k == 2 || k == 0) request();
    });
    atom_size_ = std::make_unique<ui::Slider>(0.4, 2, 1, [this](double x) {
        app_.style.atom_scale = x;
        style_changed();
    });
    bond_size_ = std::make_unique<ui::Slider>(0.4, 2, 1, [this](double x) {
        app_.style.bond_scale = x;
        style_changed();
    });
    labels_ = std::make_unique<ui::Choice>(std::vector<std::string>{"None", "Elements", "Numbers", "Charges"}, 0, [this](int k) {
        app_.style.labels = static_cast<LabelKind>(k);
        style_changed();
    });
    const auto toggle = [&](bool Style::*member) {
        return std::make_unique<ui::Switch>(false, [this, member](bool on) {
            app_.style.*member = on;
            style_changed();
        });
    };
    bond_lengths_ = toggle(&Style::bond_lengths);
    hydrogens_ = toggle(&Style::hydrogens);
    multiple_bonds_ = toggle(&Style::multiple_bonds);
    GtkWidget* molecule = ui::group("Molecule", {ui::row("Style", representation_choice_->widget()), ui::row("Atoms", atom_size_->widget()), ui::row("Bonds", bond_size_->widget()), ui::row("Labels", labels_->widget()),
                                                 ui::row("Bond lengths", bond_lengths_->widget()), ui::row("Multiple bonds", multiple_bonds_->widget()), ui::row("Hydrogen atoms", hydrogens_->widget())});

    // ---- the space around it
    background_ = std::make_unique<ui::Choice>(std::vector<std::string>{"As the window", "White", "Black", "Studio"}, 0, [this](int k) {
        app_.style.background = static_cast<Background>(k);
        style_changed();
    });
    perspective_ = toggle(&Style::perspective);
    depth_cue_ = toggle(&Style::depth_cue);
    occlusion_ = toggle(&Style::occlusion);
    outlines_ = toggle(&Style::outlines);
    axes_ = toggle(&Style::axes);
    GtkWidget* space = ui::group("Scene", {ui::row("Background", background_->widget()), ui::row("Perspective", perspective_->widget()), ui::row("Depth cue", depth_cue_->widget()),
                                           ui::row("Soft shadows", occlusion_->widget()), ui::row("Outlines", outlines_->widget()), ui::row("Axes", axes_->widget())});

    GtkWidget* content = ui::column(16, {surface_group_, slice_group_, molecule, space});
    gtk_widget_set_margin_start(content, 12);
    gtk_widget_set_margin_end(content, 12);
    gtk_widget_set_margin_top(content, 14);
    gtk_widget_set_margin_bottom(content, 14);
    GtkWidget* scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), content);
    gtk_widget_set_vexpand(scroll, TRUE);
    inspector_pane_ = ui::column(0, {scroll});
    gtk_widget_set_size_request(inspector_pane_, 282, -1);
    gtk_widget_set_overflow(inspector_pane_, GTK_OVERFLOW_HIDDEN);
    add_glass(inspector_pane_, 22);
    inspector_ = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(inspector_), GTK_REVEALER_TRANSITION_TYPE_SLIDE_LEFT);
    gtk_revealer_set_transition_duration(GTK_REVEALER(inspector_), 260);
    gtk_revealer_set_child(GTK_REVEALER(inspector_), inspector_pane_);
    gtk_revealer_set_reveal_child(GTK_REVEALER(inspector_), app_.inspector);
    gtk_widget_set_halign(inspector_, GTK_ALIGN_END);
    gtk_widget_set_margin_end(inspector_, 12);
    gtk_widget_set_margin_top(inspector_, 58);
    gtk_widget_set_margin_bottom(inspector_, 12);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay_), inspector_);
}

void Window::sync_inspector() {
    const Style& s = app_.style;
    syncing_ = true;
    look_->set(static_cast<int>(s.surface));
    opacity_->set(s.opacity);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(palette_buttons_[idx(s.palette)]), TRUE);
    representation_choice_->set(static_cast<int>(s.representation));
    atom_size_->set(s.atom_scale);
    bond_size_->set(s.bond_scale);
    labels_->set(static_cast<int>(s.labels));
    bond_lengths_->set(s.bond_lengths);
    hydrogens_->set(s.hydrogens);
    multiple_bonds_->set(s.multiple_bonds);
    background_->set(static_cast<int>(s.background));
    perspective_->set(s.perspective);
    depth_cue_->set(s.depth_cue);
    occlusion_->set(s.occlusion);
    outlines_->set(s.outlines);
    axes_->set(s.axes);
    syncing_ = false;
    const bool fields = doc_ && (!doc_->orbitals.sets.empty() || !doc_->volumes.empty());
    gtk_widget_set_visible(surface_group_, fields && choice_.has_value());
    gtk_widget_set_visible(slice_group_, fields && choice_.has_value());
    const bool potential = choice_ && choice_->kind == FieldKind::potential;
    gtk_widget_set_visible(paint_row_, potential);
    gtk_widget_set_visible(palette_row_, !potential);
    gtk_widget_set_visible(opacity_row_, s.surface == SurfaceLook::glass);
    if (doc_) slice_plane_->set_names({viewer_.plane_name(0), viewer_.plane_name(1), viewer_.plane_name(2), viewer_.plane_name(3)}, slice_choice_);
}

// ------------------------------------------------------------------------------------- computing what is shown

void Window::show_field(std::optional<FieldChoice> choice) {
    if (!doc_) return;
    const bool same = choice_ == choice;
    choice_ = choice;
    syncing_ = true;
    for (const auto& [button, c] : field_buttons_) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(button), choice && *choice == c);
    syncing_ = false;
    const int selected = choice && choice->kind == FieldKind::orbital && choice->a == set_ ? choice->b : -1;
    orbitals_->select(selected);
    levels_->select(selected);
    if (!choice) {
        surface_work_.cancel();
        slice_work_.cancel();
        field_.reset();
        paint_.reset();
        viewer_.set_surface(nullptr);
        viewer_.clear_slice();
        sync_inspector();
        request();
        return;
    }
    if (viewer_.sequence() >= 0 || viewer_.mode() >= 0) {
        // orbitals belong to the geometry of the calculation
        viewer_.show_molecule();
        update_playback();
    }
    if (same && field_) return;
    field_.reset();
    paint_.reset();
    sync_inspector();
    compute_surface(false);
}

void Window::compute_surface(bool quick) {
    if (!doc_ || !choice_) return;
    const bool potential = choice_->kind == FieldKind::potential;
    if (quick && potential) return;   // painting takes a while: when the slider rests
    const auto d = doc_;
    const FieldChoice c = *choice_, drawn = potential ? FieldChoice{FieldKind::density, c.a, 0} : c;
    struct Result {
        std::shared_ptr<const SampledField> field;
        std::shared_ptr<const Field> paint;
        std::shared_ptr<Surface> surface;
        double level = 0;
        bool fresh = false;
    };
    auto r = std::make_shared<Result>();
    r->field = field_;
    r->paint = paint_;
    r->level = level_;
    const bool orbital = c.kind == FieldKind::orbital;
    double wanted = 0;   // the isovalue of a new field; 0: chosen for it
    if (wanted_level_ > 0) wanted = wanted_level_;
    else if (orbital && doc_->orbitals.sets[idx(c.a)].hydrogenic.empty()) wanted = kept_level_;
    gtk_spinner_start(GTK_SPINNER(spinner_));
    surface_work_.run(
        [=](const Task& t) {
            if (!r->field) {
                r->field = std::make_shared<SampledField>(d, drawn, &t);
                r->fresh = true;
                r->level = wanted > 0 ? wanted : r->field->default_level();
            }
            SurfaceOptions o;
            o.level = r->level;
            o.max_points = quick ? 90000 : 700000;
            r->surface = std::make_shared<Surface>(psiview::compute_surface(*r->field->field, r->field->survey, o, &t));
            if (potential) {
                if (!r->paint) r->paint = make_field(*d, c);
                paint_mesh(r->surface->positive, *r->paint, &t);
            }
        },
        [this, r](const std::string& error) {
            gtk_spinner_stop(GTK_SPINNER(spinner_));
            if (!error.empty()) {
                toast("The surface could not be drawn: " + error);
                return;
            }
            field_ = r->field;
            paint_ = r->paint;
            if (r->fresh) {
                wanted_level_ = 0;
                set_level(r->level);
            }
            viewer_.set_surface(r->surface, paint_range_);
            update_surface_text();
            if (r->fresh && slice_on_) compute_slice();
            request();
        });
}

void Window::level_moved(double exponent) {
    set_level(std::pow(10, exponent));
    if (choice_ && choice_->kind == FieldKind::orbital) kept_level_ = level_;
    compute_surface(true);
    if (finer_) g_source_remove(finer_);
    finer_ = g_timeout_add(
        170,
        [](gpointer p) -> gboolean {
            auto* self = static_cast<Window*>(p);
            self->finer_ = 0;
            self->compute_surface(false);
            if (self->slice_on_) self->compute_slice();
            return G_SOURCE_REMOVE;
        },
        this);
}

void Window::set_level(double level) {
    level_ = level;
    if (field_) {
        const double top = std::max(field_->survey.largest(), 1e-6);
        level_slider_->range(std::log10(std::min({top / 300, level, choice_ && choice_->kind == FieldKind::orbital ? 0.002 : 1.0})), std::log10(std::max(0.9 * top, level)));
    }
    level_slider_->set(std::log10(level));
    gtk_editable_set_text(GTK_EDITABLE(level_entry_), format(level < 0.001 ? "%.2e" : (level < 0.1 ? "%.4f" : "%.3f"), level).c_str());
    update_surface_text();
}

void Window::update_surface_text() {
    if (!choice_ || !doc_ || !field_) return;
    gtk_label_set_text(GTK_LABEL(surface_text_), surface_note(*field_, *choice_, level_, viewer_.surface().get()).c_str());
    gtk_label_set_text(GTK_LABEL(paint_text_), ("−" + format("%.3f", paint_range_) + " … +" + format("%.3f", paint_range_) + " Eₕ/e").c_str());
}

void Window::compute_slice() {
    if (!doc_ || !choice_ || !slice_on_ || !field_) return;
    if (slice_choice_ == 3 && viewer_.selection().size() < 3) toast("Pick three atoms for a plane through them.");
    slice_plane_->set_names({viewer_.plane_name(0), viewer_.plane_name(1), viewer_.plane_name(2), viewer_.plane_name(3)}, slice_choice_);
    const SlicePlane plane = viewer_.slice_plane(slice_choice_, slice_offset_);
    const auto field = field_;
    const auto paint = paint_;   // the slice of the potential shows the potential
    SliceStyle style;
    style.level = paint ? 0.05 : level_;
    style.dark = viewer_.dark_background();
    const Palette& p = palettes()[idx(app_.style.palette)];
    style.positive = app_.style.swap_colours ? p.negative : p.positive;
    style.negative = app_.style.swap_colours ? p.positive : p.negative;
    auto slice = std::make_shared<std::shared_ptr<const Slice>>();
    slice_work_.run([=](const Task& t) { *slice = std::make_shared<Slice>(psiview::compute_slice(paint ? *paint : *field->field, plane, 720, &t)); },
                    [this, slice, style](const std::string& error) {
                        if (!error.empty() || !*slice || !slice_on_) return;
                        viewer_.set_slice(*slice, style);
                        const std::string note = slice_note(**slice, style.level);
                        gtk_label_set_text(GTK_LABEL(slice_note_), note.c_str());
                        gtk_widget_set_visible(slice_note_, !note.empty());
                        request();
                    });
}
