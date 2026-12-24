#include "window.h"

#include <algorithm>
#include <cmath>

#include "psiview/readers.h"
#include "psiview/text.h"

using namespace psiview;

namespace {

constexpr double kSideWidth = 296, kInspectorWidth = 282, kEdge = 12, kTop = 58;

}  // namespace

Window::Window(Application& app) : app_(app) {
    build();
    viewer_.set_style(app_.style);
    appearance_changed();
    fill_side_panel();
    sync_inspector();
    layout();
}

Window::~Window() {
    g_object_set_data(G_OBJECT(window_), "psiview-window", nullptr);   // a dialog may keep the GtkWindow longer
    if (tick_) gtk_widget_remove_tick_callback(view_, tick_);
    if (finer_) g_source_remove(finer_);
    g_clear_object(&picture_note_);
}

Window* Window::of(gpointer window) { return static_cast<Window*>(g_object_get_data(G_OBJECT(window), "psiview-window")); }

// ------------------------------------------------------------------------------------- the frame

void Window::add_glass(GtkWidget* w, float corner) {
    gtk_widget_add_css_class(w, "glass");
    glass_.push_back({w, corner});
}

void Window::build() {
    window_ = adw_application_window_new(GTK_APPLICATION(app_.gtk()));
    gtk_window_set_title(GTK_WINDOW(window_), "ΨView");
    gtk_window_set_default_size(GTK_WINDOW(window_), 1220, 780);
    gtk_widget_set_size_request(window_, 860, 520);
    g_object_set_data(G_OBJECT(window_), "psiview-window", this);
    g_signal_connect(window_, "destroy", G_CALLBACK(+[](GtkWidget*, Window* self) { delete self; }), this);

    overlay_ = gtk_overlay_new();
    view_ = gtk_gl_area_new();
    gtk_widget_set_hexpand(view_, TRUE);
    gtk_widget_set_vexpand(view_, TRUE);
    gtk_widget_set_focusable(view_, TRUE);
    ui::name(view_, "Molecule in 3D");
    gtk_gl_area_set_required_version(GTK_GL_AREA(view_), 3, 3);
    gtk_gl_area_set_allowed_apis(GTK_GL_AREA(view_), GDK_GL_API_GL);
    gtk_gl_area_set_auto_render(GTK_GL_AREA(view_), FALSE);
    gtk_overlay_set_child(GTK_OVERLAY(overlay_), view_);
    connect_view();

    build_side_panel();
    build_inspector();
    build_playback();
    build_measurement();
    build_header();
    build_welcome();

    toasts_ = adw_toast_overlay_new();
    adw_toast_overlay_set_child(ADW_TOAST_OVERLAY(toasts_), overlay_);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(window_), toasts_);
    add_actions();
    g_signal_connect_object(adw_style_manager_get_default(), "notify::dark", G_CALLBACK(+[](AdwStyleManager*, GParamSpec*, GtkWidget* w) {
                                if (Window* self = Window::of(w)) self->appearance_changed();
                            }),
                            window_, G_CONNECT_DEFAULT);
}

void Window::build_header() {
    const auto action = [](const char* icon, const char* tip, const char* name) {
        GtkWidget* b = ui::icon_button(icon, tip, nullptr);
        gtk_actionable_set_action_name(GTK_ACTIONABLE(b), name);
        return b;
    };
    const auto capsule = [&](const std::vector<GtkWidget*>& children) {
        GtkWidget* c = ui::line(1, children);
        gtk_widget_add_css_class(c, "header-glass");
        gtk_widget_set_valign(c, GTK_ALIGN_CENTER);
        add_glass(c, 19);
        return c;
    };
    const auto toggle = [&](const char* icon, const char* tip, const char* name) {
        GtkWidget* b = gtk_toggle_button_new();
        gtk_button_set_icon_name(GTK_BUTTON(b), icon);
        for (const char* c : {"flat", "circular"}) gtk_widget_add_css_class(b, c);
        gtk_widget_set_tooltip_text(b, tip);
        ui::name(b, tip);
        gtk_actionable_set_action_name(GTK_ACTIONABLE(b), name);
        return b;
    };
    side_button_ = toggle("sidebar-show-symbolic", "Side panel (F9)", "win.side-panel");
    inspector_button_ = toggle("sidebar-show-right-symbolic", "Inspector (Shift+F9)", "win.inspector");

    GMenu* view = g_menu_new();
    GMenu* along = g_menu_new();
    for (const char* axis : {"x", "y", "z"}) {
        GMenuItem* item = g_menu_item_new((std::string("Along ") + axis).c_str(), (std::string("win.look::") + axis).c_str());
        g_menu_item_set_attribute(item, "accel", "s", axis);   // shown only: see connect_view
        g_menu_append_item(along, item);
        g_object_unref(item);
    }
    g_menu_append(view, "Reset View", "win.reset-view");
    g_menu_append_section(view, nullptr, G_MENU_MODEL(along));
    g_menu_append(view, "Turn Slowly", "win.turning");
    GtkWidget* view_menu = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(view_menu), "object-rotate-right-symbolic");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(view_menu), G_MENU_MODEL(view));
    gtk_widget_set_tooltip_text(view_menu, "View");
    ui::name(view_menu, "View");
    g_object_unref(along);
    g_object_unref(view);

    GMenu* menu = g_menu_new();
    const auto section = [&](GMenu* parent, const char* label, const std::vector<std::pair<const char*, std::string>>& items) {
        GMenu* s = g_menu_new();
        for (const auto& [text, name] : items) g_menu_append(s, text, name.c_str());
        g_menu_append_section(parent, label, G_MENU_MODEL(s));
        g_object_unref(s);
    };
    section(menu, nullptr, {{"New Window", "app.new-window"}, {"Open…", "win.open"}});
    GMenu* examples = g_menu_new();
    for (std::size_t k = 0; k < app_.examples().size(); ++k) g_menu_append(examples, app_.examples()[k].title.c_str(), ("win.example(" + std::to_string(k) + ")").c_str());
    g_menu_append(examples, "Hydrogen Atom", "win.hydrogen");
    GMenu* s = g_menu_new();
    g_menu_append_submenu(s, "Examples", G_MENU_MODEL(examples));
    g_menu_append_section(menu, nullptr, G_MENU_MODEL(s));
    g_object_unref(s);
    g_object_unref(examples);
    section(menu, nullptr, {{"Save Picture…", "win.save-picture"}, {"Copy Picture", "win.copy-picture"}});
    GMenu* exports = g_menu_new();
    section(exports, nullptr, {{"Geometry as XYZ…", "win.export-xyz"}, {"Every Geometry as XYZ…", "win.export-xyz-all"}});
    section(exports, nullptr, {{"Orbital or Density as Cube…", "win.export-cube"}, {"Surface as OBJ…", "win.export-obj"}});
    s = g_menu_new();
    g_menu_append_submenu(s, "Export", G_MENU_MODEL(exports));
    g_menu_append_section(menu, nullptr, G_MENU_MODEL(s));
    g_object_unref(s);
    g_object_unref(exports);
    GMenu* look = g_menu_new();
    section(look, nullptr, {{"As the System", "win.appearance::system"}, {"Light", "win.appearance::light"}, {"Dark", "win.appearance::dark"}});
    s = g_menu_new();
    g_menu_append_submenu(s, "Appearance", G_MENU_MODEL(look));
    g_menu_append(s, "Keyboard Shortcuts", "win.show-help-overlay");
    g_menu_append(s, "About ΨView", "win.about");
    g_menu_append_section(menu, nullptr, G_MENU_MODEL(s));
    g_object_unref(s);
    g_object_unref(look);
    GtkWidget* main_menu = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(main_menu), "open-menu-symbolic");
    gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(main_menu), G_MENU_MODEL(menu));
    gtk_menu_button_set_primary(GTK_MENU_BUTTON(main_menu), TRUE);
    gtk_widget_set_tooltip_text(main_menu, "Menu");
    ui::name(main_menu, "Menu");
    g_object_unref(menu);

    title_ = ui::text("ΨView", {"header-title"}, 0.5f);
    subtitle_ = ui::text("", {"header-subtitle"}, 0.5f);
    GtkWidget* titles = ui::column(0, {title_, subtitle_});
    gtk_widget_add_css_class(titles, "title-glass");
    gtk_widget_set_valign(titles, GTK_ALIGN_CENTER);
    add_glass(titles, 21);

    const auto controls = [&](GtkPackType side) {
        GtkWidget* c = gtk_window_controls_new(side);
        gtk_widget_set_valign(c, GTK_ALIGN_CENTER);
        GtkWidget* b = capsule({c});
        g_object_bind_property(c, "empty", b, "visible", static_cast<GBindingFlags>(G_BINDING_SYNC_CREATE | G_BINDING_INVERT_BOOLEAN));
        return b;
    };
    GtkWidget* start = ui::line(8, {controls(GTK_PACK_START), capsule({side_button_, action("document-open-symbolic", "Open… (Ctrl+O)", "win.open")})});
    GtkWidget* end = ui::line(8, {capsule({action("camera-photo-symbolic", "Save picture… (Ctrl+S)", "win.save-picture"), view_menu, main_menu, inspector_button_}), controls(GTK_PACK_END)});
    GtkWidget* bar = gtk_center_box_new();
    gtk_center_box_set_start_widget(GTK_CENTER_BOX(bar), start);
    gtk_center_box_set_center_widget(GTK_CENTER_BOX(bar), titles);
    gtk_center_box_set_end_widget(GTK_CENTER_BOX(bar), end);
    gtk_widget_set_margin_start(bar, static_cast<int>(kEdge));
    gtk_widget_set_margin_end(bar, static_cast<int>(kEdge));
    gtk_widget_set_size_request(bar, -1, static_cast<int>(kTop));
    header_ = gtk_window_handle_new();
    gtk_window_handle_set_child(GTK_WINDOW_HANDLE(header_), bar);
    gtk_widget_set_valign(header_, GTK_ALIGN_START);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay_), header_);
}

void Window::build_playback() {
    const auto small = [&](const char* icon, const char* tip, std::function<void()> f) {
        GtkWidget* b = ui::icon_button(icon, tip, std::move(f));
        gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
        return b;
    };
    play_button_ = small("media-playback-start-symbolic", "Play (Space)", [this] {
        if (viewer_.mode() >= 0) viewer_.play_mode(!viewer_.playing());
        else viewer_.play_sequence(!viewer_.playing());
        update_playback();
        request();
    });
    position_ = std::make_unique<ui::Slider>(0, 1, 0, [this](double p) {
        viewer_.play_sequence(false);
        viewer_.show_frame(viewer_.sequence(), std::round(p));
        update_playback();
        request();
    });
    gtk_widget_set_size_request(position_->widget(), 190, -1);
    ui::name(position_->widget(), "Geometry");
    speed_ = std::make_unique<ui::Slider>(std::log(0.5), std::log(30), std::log(4), [this](double s) { viewer_.set_speed(std::exp(s)); });
    gtk_widget_set_size_request(speed_->widget(), 74, -1);
    gtk_widget_set_tooltip_text(speed_->widget(), "Speed");
    ui::name(speed_->widget(), "Speed");
    amplitude_ = std::make_unique<ui::Slider>(0.3, 3, 1, [this](double a) {
        viewer_.set_amplitude(a);
        request();
    });
    gtk_widget_set_size_request(amplitude_->widget(), 120, -1);
    ui::name(amplitude_->widget(), "Amplitude");
    arrows_button_ = gtk_toggle_button_new_with_label("Arrows");
    gtk_widget_add_css_class(arrows_button_, "flat");
    gtk_widget_set_valign(arrows_button_, GTK_ALIGN_CENTER);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(arrows_button_), TRUE);
    ui::on(arrows_button_, "toggled", [this] {
        viewer_.set_arrows(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(arrows_button_)));
        request();
    });
    speed_box_ = ui::line(4, {small("media-skip-backward-symbolic", "Previous (,)", [this] { step(-1); }), small("media-skip-forward-symbolic", "Next (.)", [this] { step(1); }), position_->widget(),
                              gtk_image_new_from_icon_name("power-profile-performance-symbolic"), speed_->widget()});
    amplitude_box_ = ui::line(6, {ui::text("Amplitude", {"dim"}), amplitude_->widget(), arrows_button_});
    play_label_ = ui::text("", {"numeric"});
    gtk_label_set_width_chars(GTK_LABEL(play_label_), 13);
    playback_ = ui::line(6, {play_button_, speed_box_, amplitude_box_, play_label_});
    gtk_widget_add_css_class(playback_, "playback");
    gtk_widget_set_halign(playback_, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(playback_, GTK_ALIGN_END);
    gtk_widget_set_margin_bottom(playback_, 16);
    gtk_widget_set_visible(playback_, FALSE);
    add_glass(playback_, 24);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay_), playback_);
}

void Window::build_measurement() {
    measurement_text_ = ui::text("", {"numeric"});
    gtk_label_set_selectable(GTK_LABEL(measurement_text_), TRUE);
    gtk_widget_set_can_focus(measurement_text_, FALSE);
    keep_button_ = ui::icon_button("view-pin-symbolic", "Keep this measurement (K)", nullptr);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(keep_button_), "win.keep-measurement");
    GtkWidget* clear = ui::icon_button("window-close-symbolic", "Clear measurements (Escape)", nullptr);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(clear), "win.clear-measurements");
    measurement_ = ui::line(6, {measurement_text_, keep_button_, clear});
    gtk_widget_add_css_class(measurement_, "measurement");
    gtk_widget_set_halign(measurement_, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(measurement_, GTK_ALIGN_START);
    gtk_widget_set_margin_top(measurement_, static_cast<int>(kTop) + 8);
    gtk_widget_set_visible(measurement_, FALSE);
    add_glass(measurement_, 22);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay_), measurement_);
}

void Window::build_welcome() {
    GtkWidget* icon = gtk_image_new_from_icon_name("org.psilab.PsiView");
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 104);
    GtkWidget* open = gtk_button_new_with_label("Open a File…");
    for (const char* c : {"suggested-action", "pill"}) gtk_widget_add_css_class(open, c);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(open), "win.open");
    gtk_widget_set_halign(open, GTK_ALIGN_CENTER);
    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_column_homogeneous(GTK_GRID(grid), TRUE);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
    int k = 0;
    const auto add = [&](const std::string& title, const std::string& about, const std::string& action) {
        GtkWidget* b = gtk_button_new();
        gtk_widget_add_css_class(b, "example");
        gtk_button_set_child(GTK_BUTTON(b), ui::column(1, {ui::text(title, {"strong"}), ui::text(about, {"note"})}));
        gtk_actionable_set_detailed_action_name(GTK_ACTIONABLE(b), action.c_str());
        gtk_grid_attach(GTK_GRID(grid), b, k % 2, k / 2, 1, 1);
        ++k;
    };
    for (std::size_t e = 0; e < app_.examples().size() && e < 7; ++e) add(app_.examples()[e].title, app_.examples()[e].about, "win.example(" + std::to_string(e) + ")");
    add("Hydrogen atom", "Every orbital, exactly", "win.hydrogen");
    welcome_box_ = ui::column(12, {icon, ui::text("ΨView", {"welcome-title"}, 0.5f), ui::text("Molecules and orbitals in 3D", {"dim"}, 0.5f), open,
                                   ui::text("Files of ΨLab, Gaussian, ORCA, Psi4 and others, or drop one here", {"note"}, 0.5f), grid});
    gtk_widget_add_css_class(welcome_box_, "welcome");
    gtk_widget_set_size_request(welcome_box_, 560, -1);
    gtk_widget_set_halign(welcome_box_, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(welcome_box_, GTK_ALIGN_CENTER);
    gtk_widget_set_visible(welcome_box_, FALSE);
    add_glass(welcome_box_, 30);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay_), welcome_box_);
}

void Window::set_welcome(bool on) {
    welcome_ = on;
    gtk_widget_set_visible(welcome_box_, on);
    gtk_revealer_set_reveal_child(GTK_REVEALER(side_), !on && app_.side_panel);
    gtk_revealer_set_reveal_child(GTK_REVEALER(inspector_), !on && app_.inspector);
    gtk_widget_set_sensitive(side_button_, !on);
    gtk_widget_set_sensitive(inspector_button_, !on);
    viewer_.set_turning(on);
    if (on) {
        gtk_label_set_text(GTK_LABEL(title_), "ΨView");
        gtk_widget_set_visible(subtitle_, FALSE);
    }
    layout();
    update_playback();
    update_measurement();
    request();
}

void Window::toast(const std::string& message) {
    AdwToast* t = adw_toast_new(message.c_str());
    adw_toast_set_use_markup(t, FALSE);
    adw_toast_set_timeout(t, 6);
    adw_toast_overlay_add_toast(ADW_TOAST_OVERLAY(toasts_), t);
}

// ------------------------------------------------------------------------------------- the 3D view

void Window::connect_view() {
    g_signal_connect(view_, "realize", G_CALLBACK(+[](GtkGLArea* area, Window* self) {
                         gtk_gl_area_make_current(area);
                         if (gtk_gl_area_get_error(area)) return;
                         try {
                             self->renderer_ = std::make_unique<GLRenderer>();
                             self->request();
                         } catch (const std::exception& e) {
                             GError* error = g_error_new(GDK_GL_ERROR, GDK_GL_ERROR_NOT_AVAILABLE, "ΨView cannot draw on this computer: %s", e.what());
                             gtk_gl_area_set_error(area, error);
                             g_error_free(error);
                         }
                     }),
                     this);
    g_signal_connect(view_, "unrealize", G_CALLBACK(+[](GtkGLArea* area, Window* self) {
                         gtk_gl_area_make_current(area);
                         if (!gtk_gl_area_get_error(area)) self->renderer_.reset();
                     }),
                     this);
    g_signal_connect(view_, "render", G_CALLBACK(+[](GtkGLArea*, GdkGLContext*, Window* self) -> gboolean { return self->render(); }), this);
    g_signal_connect(view_, "resize", G_CALLBACK(+[](GtkGLArea*, int, int, Window* self) {
                         self->layout();
                         self->request();
                     }),
                     this);

    // turning with the first button, moving with the others or Shift, rolling with Alt; a press without a way is a click
    GtkGesture* drag = gtk_gesture_drag_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(drag), 0);
    g_signal_connect(drag, "drag-begin", G_CALLBACK(+[](GtkGestureDrag* g, double x, double y, Window* self) {
                         gtk_widget_grab_focus(self->view_);
                         self->drag_x_ = x;
                         self->drag_y_ = y;
                         self->drag_button_ = gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(g));
                         self->viewer_.press(x, y);
                         self->request();
                     }),
                     this);
    g_signal_connect(drag, "drag-update", G_CALLBACK(+[](GtkGestureDrag* g, double dx, double dy, Window* self) {
                         if (std::hypot(dx, dy) < 3 && self->drag_button_ < 100) return;
                         const GdkModifierType m = gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(g));
                         const double x = self->drag_x_ + dx;
                         const double y = self->drag_y_ + dy;
                         const guint button = self->drag_button_ % 100;
                         if (self->drag_button_ < 100) self->drag_button_ += 100;   // it is a drag now
                         if (button != 1 || (m & GDK_SHIFT_MASK)) self->viewer_.drag_move(x, y);
                         else if (m & GDK_ALT_MASK) self->viewer_.drag_roll(x, y);
                         else self->viewer_.drag(x, y, self->now());
                         self->request();
                     }),
                     this);
    g_signal_connect(drag, "drag-end", G_CALLBACK(+[](GtkGestureDrag*, double, double, Window* self) {
                         if (self->drag_button_ < 100) {
                             if (self->drag_button_ == 1 && !self->welcome_) {
                                 // a double click beside the molecule resets the view
                                 const bool beside = self->viewer_.atom_at(self->drag_x_, self->drag_y_) < 0;
                                 if (beside && self->now() - self->clicked_beside_ < 0.4) self->viewer_.reset_view();
                                 self->clicked_beside_ = beside ? self->now() : -1;
                                 self->viewer_.click(self->drag_x_, self->drag_y_);
                                 self->update_measurement();
                             }
                         }
                         self->viewer_.release(self->now());
                         self->drag_button_ = 0;
                         self->request();
                     }),
                     this);
    gtk_widget_add_controller(view_, GTK_EVENT_CONTROLLER(drag));

    GtkEventController* scroll = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
    g_signal_connect(scroll, "scroll", G_CALLBACK(+[](GtkEventControllerScroll* c, double, double dy, Window* self) -> gboolean {
                         const bool pixels = gtk_event_controller_scroll_get_unit(c) == GDK_SCROLL_UNIT_SURFACE;
                         self->viewer_.zoom(std::exp(-dy * (pixels ? 0.008 : 0.12)));
                         self->request();
                         return TRUE;
                     }),
                     this);
    gtk_widget_add_controller(view_, scroll);

    GtkGesture* zoom = gtk_gesture_zoom_new();
    g_signal_connect(zoom, "begin", G_CALLBACK(+[](GtkGesture*, GdkEventSequence*, Window* self) { self->pinch_ = 1; }), this);
    g_signal_connect(zoom, "scale-changed", G_CALLBACK(+[](GtkGestureZoom*, double s, Window* self) {
                         self->viewer_.zoom(s / self->pinch_);
                         self->pinch_ = s;
                         self->request();
                     }),
                     this);
    gtk_widget_add_controller(view_, GTK_EVENT_CONTROLLER(zoom));

    GtkEventController* motion = gtk_event_controller_motion_new();
    g_signal_connect(motion, "motion", G_CALLBACK(+[](GtkEventControllerMotion*, double x, double y, Window* self) {
                         self->pointer_x_ = x;
                         self->pointer_y_ = y;
                         if (self->drag_button_ || self->welcome_) return;
                         const auto before = self->viewer_.picture_version();
                         self->viewer_.hover(x, y);
                         if (self->viewer_.picture_version() != before) self->request();
                     }),
                     this);
    g_signal_connect(motion, "leave", G_CALLBACK(+[](GtkEventControllerMotion*, Window* self) {
                         self->viewer_.hover(-1e6, -1e6);
                         self->request();
                     }),
                     this);
    gtk_widget_add_controller(view_, motion);

    // the arrow keys turn, with Shift faster; + and - zoom
    GtkEventController* keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint key, guint, GdkModifierType m, Window* self) -> gboolean {
                         if (m & (GDK_CONTROL_MASK | GDK_ALT_MASK)) return FALSE;
                         const double a = m & GDK_SHIFT_MASK ? 0.35 : 0.09;
                         switch (key) {
                             case GDK_KEY_Left: self->viewer_.turn(-a, 0); break;
                             case GDK_KEY_Right: self->viewer_.turn(a, 0); break;
                             case GDK_KEY_Up: self->viewer_.turn(0, -a); break;
                             case GDK_KEY_Down: self->viewer_.turn(0, a); break;
                             case GDK_KEY_plus: case GDK_KEY_equal: case GDK_KEY_KP_Add: self->viewer_.zoom(1.12); break;
                             case GDK_KEY_minus: case GDK_KEY_KP_Subtract: self->viewer_.zoom(1 / 1.12); break;
                             default: return FALSE;
                         }
                         self->request();
                         return TRUE;
                     }),
                     this);
    gtk_widget_add_controller(view_, keys);

    // Keys without Ctrl for the whole window. They are no accelerators of the application: those would come before text fields,
    // dialogs and menus: a point typed into the isovalue would be the next orbital, and Escape would not close a dialog.
    GtkEventController* letters = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(letters, GTK_PHASE_CAPTURE);
    g_signal_connect(letters, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint key, guint, GdkModifierType m, Window* self) -> gboolean {
                         if (m & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_SUPER_MASK | GDK_META_MASK)) return FALSE;
                         GtkWidget* focus = gtk_window_get_focus(GTK_WINDOW(self->window_));
                         if (focus && (GTK_IS_EDITABLE(focus) || gtk_widget_get_ancestor(focus, GTK_TYPE_POPOVER))) return FALSE;
                         if (adw_application_window_get_visible_dialog(ADW_APPLICATION_WINDOW(self->window_))) return FALSE;
                         const char* action = nullptr;
                         switch (gdk_keyval_to_lower(key)) {
                             case GDK_KEY_x: action = "look::x"; break;
                             case GDK_KEY_y: action = "look::y"; break;
                             case GDK_KEY_z: action = "look::z"; break;
                             case GDK_KEY_k: action = "keep-measurement"; break;
                             case GDK_KEY_Escape: action = "clear-measurements"; break;
                             case GDK_KEY_period: action = "next"; break;
                             case GDK_KEY_comma: action = "previous"; break;
                             case GDK_KEY_space:
                                 if (!gtk_widget_get_visible(self->playback_)) return FALSE;
                                 action = "play";
                                 break;
                             default: return FALSE;
                         }
                         char* name = nullptr;
                         GVariant* target = nullptr;
                         if (g_action_parse_detailed_name(action, &name, &target, nullptr)) g_action_group_activate_action(G_ACTION_GROUP(self->window_), name, target);
                         g_free(name);
                         if (target) g_variant_unref(target);
                         return TRUE;
                     }),
                     this);
    gtk_widget_add_controller(window_, letters);

    GtkDropTarget* drop = gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
    g_signal_connect(drop, "drop", G_CALLBACK(+[](GtkDropTarget*, const GValue* value, double, double, Window* self) -> gboolean {
                         GSList* files = gdk_file_list_get_files(static_cast<GdkFileList*>(g_value_get_boxed(value)));
                         if (!files) return FALSE;
                         if (char* path = g_file_get_path(G_FILE(files->data))) {
                             self->open(path);
                             g_free(path);
                         }
                         g_slist_free(files);
                         return TRUE;
                     }),
                     this);
    gtk_widget_add_controller(overlay_, GTK_EVENT_CONTROLLER(drop));
}

std::vector<GlassPane> Window::panes() {
    std::vector<GlassPane> out;
    for (const Glass& g : glass_) {
        if (!gtk_widget_get_mapped(g.widget)) continue;
        graphene_rect_t r;
        if (!gtk_widget_compute_bounds(g.widget, view_, &r)) continue;
        GlassPane p;
        p.x = r.origin.x;
        p.y = r.origin.y;
        p.width = r.size.width;
        p.height = r.size.height;
        p.corner = g.corner;
        // a panel that slides in or out
        if (g.widget == side_pane_ || g.widget == inspector_pane_) {
            GtkWidget* revealer = g.widget == side_pane_ ? side_ : inspector_;
            if (!gtk_revealer_get_child_revealed(GTK_REVEALER(revealer)) && !gtk_revealer_get_reveal_child(GTK_REVEALER(revealer))) continue;
        }
        out.push_back(p);
    }
    return out;
}

bool Window::render() {
    if (!renderer_) return false;
    GLint target = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
    const int s = gtk_widget_get_scale_factor(view_), w = gtk_widget_get_width(view_) * s, h = gtk_widget_get_height(view_) * s;
    more_pictures_ = renderer_->draw(viewer_, w, h, static_cast<GLuint>(target), panes(), adw_style_manager_get_dark(adw_style_manager_get_default()), moving_);
    return true;
}

void Window::request() {
    still_ = 0;
    if (gtk_widget_get_realized(view_)) gtk_gl_area_queue_render(GTK_GL_AREA(view_));
    if (!tick_)
        tick_ = gtk_widget_add_tick_callback(
            view_,
            [](GtkWidget*, GdkFrameClock*, gpointer self) -> gboolean {
                static_cast<Window*>(self)->tick();
                return static_cast<Window*>(self)->tick_ ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
            },
            this, nullptr);
}

void Window::tick() {
    const auto before = seen_;
    const bool moving = viewer_.advance(now());
    seen_ = viewer_.picture_version();
    moving_ = moving || (drag_button_ != 0 && seen_ != before);
    if (moving && viewer_.playing()) update_playback();
    // half a second after the last change (panels may still slide) the clock stops: a picture at rest costs nothing
    const bool sliding = still_ < 30;
    if (moving || more_pictures_ || sliding) gtk_gl_area_queue_render(GTK_GL_AREA(view_));
    if (moving || more_pictures_) still_ = std::min(still_, 1);
    if (++still_ > 40) tick_ = 0;
}

void Window::layout() {
    Viewport v;
    v.width = std::max(1, gtk_widget_get_width(view_));
    v.height = std::max(1, gtk_widget_get_height(view_));
    v.top = kTop;
    v.left = !welcome_ && app_.side_panel ? kSideWidth + kEdge : 0;
    v.right = !welcome_ && app_.inspector ? kInspectorWidth + kEdge : 0;
    v.bottom = playback_ && gtk_widget_get_visible(playback_) ? 76 : 10;
    viewer_.set_viewport(v);
    // what is centred is centred in the free part
    for (GtkWidget* w : {playback_, measurement_}) {
        if (!w) continue;
        gtk_widget_set_margin_start(w, static_cast<int>(v.left));
        gtk_widget_set_margin_end(w, static_cast<int>(v.right));
    }
}

// ------------------------------------------------------------------------------------- what follows from the state

void Window::update_measurement() {
    const std::string m = viewer_.measurement();
    const std::size_t kept = viewer_.kept_measurements();
    gtk_widget_set_visible(measurement_, !welcome_ && (!m.empty() || kept > 0));
    gtk_label_set_text(GTK_LABEL(measurement_text_), m.empty() ? (std::to_string(kept) + (kept == 1 ? " measurement kept" : " measurements kept")).c_str() : m.c_str());
    gtk_widget_set_visible(keep_button_, viewer_.selection().size() >= 2);
    if (atoms_ && doc_) atoms_->select(viewer_.selection().empty() ? -1 : viewer_.selection().back());
    if (slice_plane_ && slice_choice_ == 3 && viewer_.selection().size() >= 3) compute_slice();
}

void Window::update_playback() {
    const bool sequence = viewer_.sequence() >= 0, mode = viewer_.mode() >= 0;
    const bool visible = !welcome_ && doc_ && (sequence || mode);
    if (gtk_widget_get_visible(playback_) != visible) {
        gtk_widget_set_visible(playback_, visible);
        layout();
    }
    if (!visible) return;
    gtk_button_set_icon_name(GTK_BUTTON(play_button_), viewer_.playing() ? "media-playback-pause-symbolic" : "media-playback-start-symbolic");
    gtk_widget_set_visible(speed_box_, sequence);
    gtk_widget_set_visible(amplitude_box_, mode);
    if (sequence) {
        const Sequence& s = doc_->sequences[static_cast<std::size_t>(viewer_.sequence())];
        const int k = viewer_.frame();
        position_->range(0, std::max<double>(1, static_cast<double>(s.frames.size() - 1)));
        position_->set(viewer_.position());
        const Frame& f = s.frames[static_cast<std::size_t>(k)];
        gtk_label_set_text(GTK_LABEL(play_label_), has(f.parameter) ? (pretty(f.parameter, s.unit == "°" ? 1 : 3) + s.unit).c_str() : f.label.c_str());
        gtk_widget_set_tooltip_text(play_label_, (f.label + (has(f.energy) ? "\nE = " + pretty(f.energy, 8) + " Eₕ" : "")).c_str());
        if (energies_) energies_->at(viewer_.position());
    } else {
        const NormalMode& m = doc_->vibrations.modes[static_cast<std::size_t>(viewer_.mode())];
        gtk_label_set_text(GTK_LABEL(play_label_), ((m.imaginary() ? pretty(-m.wavenumber, 1) + "i" : pretty(m.wavenumber, 1)) + " cm⁻¹").c_str());
        gtk_widget_set_tooltip_text(play_label_, nullptr);
    }
}

void Window::step(int by) {
    if (!doc_) return;
    if (viewer_.sequence() >= 0) {
        viewer_.play_sequence(false);
        viewer_.show_frame(viewer_.sequence(), viewer_.frame() + by);
        update_playback();
    } else if (viewer_.mode() >= 0) {
        const int n = static_cast<int>(doc_->vibrations.modes.size());
        show_mode(std::max(0, std::min(viewer_.mode() + by, n - 1)));
        if (modes_) modes_->select(viewer_.mode());
    } else if (choice_ && choice_->kind == FieldKind::orbital) {
        const int n = static_cast<int>(doc_->orbitals.sets[static_cast<std::size_t>(choice_->a)].orbitals.size());
        show_field(FieldChoice{FieldKind::orbital, choice_->a, std::max(0, std::min(choice_->b + by, n - 1))});
    }
    request();
}

void Window::style_changed() {
    viewer_.set_style(app_.style);
    compute_slice();
    app_.save();
    request();
}

void Window::appearance_changed() {
    app_.style.dark = adw_style_manager_get_dark(adw_style_manager_get_default());
    viewer_.set_style(app_.style);
    compute_slice();
    if (levels_) levels_->redraw();
    if (energies_) energies_->redraw();
    if (spectrum_) spectrum_->redraw();
    request();
}

// ------------------------------------------------------------------------------------- actions

void Window::add_actions() {
    using Call = std::function<void(GVariant*)>;
    const auto add = [&](const char* name, const GVariantType* type, GVariant* state, Call f) {
        GSimpleAction* a = state ? g_simple_action_new_stateful(name, type, state) : g_simple_action_new(name, type);
        g_signal_connect_data(
            a, "activate", G_CALLBACK(+[](GSimpleAction*, GVariant* v, gpointer p) { (*static_cast<Call*>(p))(v); }), new Call(std::move(f)), [](gpointer p, GClosure*) { delete static_cast<Call*>(p); }, G_CONNECT_DEFAULT);
        g_action_map_add_action(G_ACTION_MAP(window_), G_ACTION(a));
        g_object_unref(a);
        return a;
    };
    const auto simple = [&](const char* name, std::function<void()> f) { add(name, nullptr, nullptr, [f = std::move(f)](GVariant*) { f(); }); };
    // a switch: its state is shown by the buttons and menus bound to it
    const auto flip = [&](const char* name, bool on, std::function<void(bool)> f) {
        add(name, nullptr, g_variant_new_boolean(on), [this, name, f = std::move(f)](GVariant*) {
            GAction* a = g_action_map_lookup_action(G_ACTION_MAP(window_), name);
            GVariant* state = g_action_get_state(a);
            const bool next = !g_variant_get_boolean(state);
            g_variant_unref(state);
            g_simple_action_set_state(G_SIMPLE_ACTION(a), g_variant_new_boolean(next));
            f(next);
        });
    };
    simple("open", [this] { choose_file(); });
    simple("save-picture", [this] { save_picture(); });
    simple("copy-picture", [this] { copy_picture(); });
    simple("export-xyz", [this] { export_xyz(false); });
    simple("export-xyz-all", [this] { export_xyz(true); });
    simple("export-cube", [this] { export_cube(); });
    simple("export-obj", [this] { export_obj(); });
    simple("reset-view", [this] {
        viewer_.reset_view();
        request();
    });
    simple("next", [this] { step(1); });
    simple("previous", [this] { step(-1); });
    simple("play", [this] {
        if (gtk_widget_get_visible(playback_)) gtk_widget_activate(play_button_);
    });
    simple("keep-measurement", [this] {
        viewer_.keep_measurement();
        update_measurement();
        request();
    });
    simple("clear-measurements", [this] {
        viewer_.clear_measurements();
        update_measurement();
        request();
    });
    simple("hydrogen", [this] { show_document(std::make_shared<Document>(hydrogen_document(1, 7)), "3d z²"); });
    simple("about", [this] {
        AdwDialog* w = adw_about_dialog_new();
        g_object_set(w, "application-name", "ΨView", "application-icon", "org.psilab.PsiView", "version", PSIVIEW_VERSION, "comments",
                     "Molecules and orbitals in 3D: a viewer for the results of ΨLab and other quantum-chemistry programs.", "website", "https://github.com/karoly-kubicsko/PsiView-macOS", nullptr);
        if (renderer_) adw_about_dialog_set_debug_info(ADW_ABOUT_DIALOG(w), ("Graphics: " + renderer_->name()).c_str());
        adw_dialog_present(w, window_);
    });
    add("example", G_VARIANT_TYPE_INT32, nullptr, [this](GVariant* v) {
        const std::size_t k = static_cast<std::size_t>(g_variant_get_int32(v));
        if (k < app_.examples().size()) open(app_.example_path(app_.examples()[k]), app_.examples()[k].show);
    });
    add("page", G_VARIANT_TYPE_INT32, nullptr, [this](GVariant* v) {
        if (!welcome_) set_page(g_variant_get_int32(v));
    });
    add("look", G_VARIANT_TYPE_STRING, nullptr, [this](GVariant* v) {
        viewer_.look_along(g_variant_get_string(v, nullptr)[0] - 'x');
        request();
    });
    flip("turning", false, [this](bool on) {
        viewer_.set_turning(on);
        request();
    });
    flip("side-panel", app_.side_panel, [this](bool on) {
        app_.side_panel = on;
        gtk_revealer_set_reveal_child(GTK_REVEALER(side_), on && !welcome_);
        app_.save();
        layout();
        request();
    });
    flip("inspector", app_.inspector, [this](bool on) {
        app_.inspector = on;
        gtk_revealer_set_reveal_child(GTK_REVEALER(inspector_), on && !welcome_);
        app_.save();
        layout();
        request();
    });
    static const char* const looks[] = {"system", "light", "dark"};
    add("appearance", G_VARIANT_TYPE_STRING, g_variant_new_string(looks[app_.appearance]), [this](GVariant* v) {
        const std::string s = g_variant_get_string(v, nullptr);
        g_simple_action_set_state(G_SIMPLE_ACTION(g_action_map_lookup_action(G_ACTION_MAP(window_), "appearance")), g_variant_new_string(s.c_str()));
        app_.set_appearance(s == "light" ? 1 : (s == "dark" ? 2 : 0));
    });

    // the window of the keyboard shortcuts
    static const char* const help =
        "<interface><object class='GtkShortcutsWindow' id='help'><property name='modal'>1</property><child><object class='GtkShortcutsSection'><property name='section-name'>all</property><property name='max-height'>12</property>"
        "<child><object class='GtkShortcutsGroup'><property name='title'>View</property>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Turn</property><property name='accelerator'>Left Right Up Down</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Zoom</property><property name='accelerator'>plus minus</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Reset the view</property><property name='accelerator'>&lt;Control&gt;0</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Along x, y, z</property><property name='accelerator'>x y z</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Side panel</property><property name='accelerator'>F9</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Inspector</property><property name='accelerator'>&lt;Shift&gt;F9</property></object></child></object></child>"
        "<child><object class='GtkShortcutsGroup'><property name='title'>Pointer</property>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Turn</property><property name='subtitle'>Drag; with Alt about the line of sight</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Move</property><property name='subtitle'>Shift and drag, or drag with the right button</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Measure</property><property name='subtitle'>Click two, three or four atoms</property></object></child></object></child>"
        "<child><object class='GtkShortcutsGroup'><property name='title'>Content</property>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Molecule, orbitals, motion</property><property name='accelerator'>&lt;Control&gt;1...3</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Previous, next orbital, mode or geometry</property><property name='accelerator'>comma period</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Play and pause</property><property name='accelerator'>space</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Keep the measurement</property><property name='accelerator'>k</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Clear measurements</property><property name='accelerator'>Escape</property></object></child></object></child>"
        "<child><object class='GtkShortcutsGroup'><property name='title'>Files</property>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Open</property><property name='accelerator'>&lt;Control&gt;o</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Save a picture</property><property name='accelerator'>&lt;Control&gt;s</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>Copy the picture</property><property name='accelerator'>&lt;Control&gt;&lt;Shift&gt;c</property></object></child>"
        "<child><object class='GtkShortcutsShortcut'><property name='title'>New window</property><property name='accelerator'>&lt;Control&gt;n</property></object></child></object></child>"
        "</object></child></object></interface>";
    GtkBuilder* b = gtk_builder_new_from_string(help, -1);
    gtk_application_window_set_help_overlay(GTK_APPLICATION_WINDOW(window_), GTK_SHORTCUTS_WINDOW(gtk_builder_get_object(b, "help")));
    g_object_unref(b);
}
