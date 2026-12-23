// Opening files, saving pictures, exporting.
#include <algorithm>
#include <cmath>

#include "psiview/export.h"
#include "psiview/readers.h"
#include "psiview/text.h"
#include "psiview/writers.h"
#include "window.h"

using namespace psiview;

namespace {

GdkTexture* texture_of(const Image& im) {
    GBytes* bytes = g_bytes_new(im.rgba.data(), im.rgba.size());
    GdkTexture* t = gdk_memory_texture_new(im.width, im.height, GDK_MEMORY_R8G8B8A8, bytes, static_cast<gsize>(im.width) * 4);
    g_bytes_unref(bytes);
    return t;
}

// The path a dialog gave, "" if it was closed
std::string chosen(GFile* f, GError* error) {
    std::string path;
    if (f) {
        if (char* p = g_file_get_path(f)) {
            path = p;
            g_free(p);
        }
        g_object_unref(f);
    }
    if (error) g_error_free(error);
    return path;
}

}  // namespace

std::string Window::stem() const {
    std::string s = doc_ ? doc_->name : "molecule";
    const auto dot = s.rfind('.');
    if (dot != std::string::npos && dot > 0) s.resize(dot);
    return s.empty() ? "molecule" : s;
}

void Window::open(const std::string& path, const std::string& show) {
    auto d = std::make_shared<std::shared_ptr<const Document>>();
    loading_.run([d, path](const Task&) { *d = std::make_shared<Document>(read_file(path)); },
                 [this, d, path, show](const std::string& error) {
                     if (!error.empty()) {
                         AdwDialog* a = adw_alert_dialog_new("The File Cannot Be Shown", nullptr);
                         const auto slash = path.find_last_of('/');
                         adw_alert_dialog_set_body(ADW_ALERT_DIALOG(a), ("“" + path.substr(slash == std::string::npos ? 0 : slash + 1) + "”: " + error).c_str());
                         adw_alert_dialog_add_response(ADW_ALERT_DIALOG(a), "close", "Close");
                         pending_.reset();
                         if (!doc_) welcome();
                         adw_dialog_present(a, window_);
                         return;
                     }
                     show_document(*d, show);
                     if (pending_) {
                         apply(*pending_);
                         pending_.reset();
                     }
                     if (show.empty()) {
                         if (char* uri = g_filename_to_uri(path.c_str(), nullptr, nullptr)) {
                             gtk_recent_manager_add_item(gtk_recent_manager_get_default(), uri);
                             g_free(uri);
                         }
                     }
                 });
}

void Window::show_document(std::shared_ptr<const Document> d, const std::string& show) {
    surface_work_.cancel();
    slice_work_.cancel();
    gtk_spinner_stop(GTK_SPINNER(spinner_));
    doc_ = std::move(d);
    choice_.reset();
    field_.reset();
    paint_.reset();
    kept_level_ = wanted_level_ = 0;
    slice_on_ = false;
    slice_choice_ = 0;
    slice_offset_ = 0;
    slice_switch_->set(false);
    slice_slider_->set(0);
    gtk_widget_set_visible(slice_rows_, FALSE);
    set_welcome(false);
    viewer_.set_document(doc_);
    gtk_label_set_text(GTK_LABEL(title_), doc_->title.c_str());
    std::string sub = doc_->name;
    if (!doc_->level.empty() && doc_->level != "exact") sub += "  ·  " + doc_->level;
    gtk_label_set_text(GTK_LABEL(subtitle_), sub.c_str());
    gtk_widget_set_visible(subtitle_, sub != doc_->title);
    gtk_window_set_title(GTK_WINDOW(window_), (doc_->title + " – ΨView").c_str());
    fill_side_panel();
    update_measurement();

    // what the file is about comes first: orbitals, else its motion, else the molecule
    const std::string wanted = lower(show);
    const bool orbitals = !doc_->orbitals.sets.empty() || !doc_->volumes.empty(), motion = !doc_->sequences.empty() || !doc_->vibrations.modes.empty();
    if (wanted == "mode" && !doc_->vibrations.modes.empty()) {
        set_page(2);
        show_mode(0);
    } else if (wanted == "sequence" && !doc_->sequences.empty()) {
        set_page(2);
        show_sequence(0, 0);
        viewer_.play_sequence(true);
    } else if (orbitals) {
        set_page(1);
        std::optional<FieldChoice> c = find_field(*doc_, show, "");
        if (!c && wanted != "none") c = find_field(*doc_, "", "");
        if (c && c->kind == FieldKind::orbital && doc_->orbitals.nuclear_charge > 0 && show.empty()) c->b = 0;
        show_field(c);
    } else {
        set_page(motion ? 2 : 0);
        if (motion && doc_->vibrations.modes.empty() && !doc_->sequences.empty()) show_sequence(0, 0);
    }
    sync_inspector();
    update_playback();
    request();
}

// The first window without a file: a turning orbital behind the welcome
void Window::welcome() {
    if (!app_.examples().empty()) {
        try {
            doc_ = std::make_shared<Document>(read_file(app_.example_path(app_.examples()[0])));
        } catch (const std::exception& e) {
            g_warning("%s", e.what());
        }
    }
    if (!doc_) doc_ = std::make_shared<Document>(hydrogen_document(1, 4));
    viewer_.set_document(doc_);
    show_field(find_field(*doc_, "", ""));
    set_welcome(true);
}

// The options of the command line, for the first file
void Window::apply(const Options& o) {
    if (!doc_) return;
    if (!o.set.empty() || o.isovalue > 0 || o.slice > 0) {
        const std::optional<FieldChoice> c = o.set.empty() ? choice_ : find_field(*doc_, o.show, o.set);
        if (!c && lower(o.show) != "none") toast("The file has no “" + o.show + "” in the set “" + o.set + "”.");
        wanted_level_ = o.isovalue;
        if (o.slice > 0) {
            slice_choice_ = std::min(o.slice, 3) - 1;
            slice_on_ = true;
            slice_switch_->set(true);
            gtk_widget_set_visible(slice_rows_, TRUE);
        }
        if (c && c->kind == FieldKind::orbital) set_orbital_set(c->a);
        field_.reset();
        show_field(c);
    }
    if (o.mode > 0 && static_cast<std::size_t>(o.mode) <= doc_->vibrations.modes.size()) {
        set_page(2);
        show_mode(o.mode - 1);
    }
    if (o.frame > 0 && !doc_->sequences.empty()) {
        set_page(2);
        show_sequence(0, o.frame - 1);
    }
    if (!o.view.empty()) {
        viewer_.look_along(o.view.back() - 'x', o.view[0] == '-');
        viewer_.camera().finish();
    }
    if (o.turn != 0 || o.tilt != 0) viewer_.turn(o.turn * kPi / 180, o.tilt * kPi / 180);
    if (o.zoom != 1) viewer_.zoom(o.zoom);
}

void Window::choose_file() {
    GtkFileDialog* dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, "Open");
    GListStore* filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    const auto add = [&](const char* name, const std::vector<std::string>& extensions) {
        GtkFileFilter* f = gtk_file_filter_new();
        gtk_file_filter_set_name(f, name);
        if (extensions.empty()) gtk_file_filter_add_pattern(f, "*");
        for (const std::string& e : extensions) gtk_file_filter_add_suffix(f, e.c_str());
        g_list_store_append(filters, f);
        g_object_unref(f);
    };
    add("Everything ΨView opens", file_extensions());
    for (const FormatInfo& f : file_formats()) add(f.name, std::vector<std::string>(f.extensions.begin(), f.extensions.end()));
    add("All files", {});
    gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
    g_object_unref(filters);
    g_object_ref(window_);
    gtk_file_dialog_open(
        dialog, GTK_WINDOW(window_), nullptr,
        [](GObject* source, GAsyncResult* result, gpointer window) {
            GError* error = nullptr;
            GFile* f = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), result, &error);
            const std::string path = chosen(f, error);
            Window* self = Window::of(window);   // the window may have been closed under the dialog
            if (self && !path.empty()) self->open(path);
            g_object_unref(window);
        },
        window_);
    g_object_unref(dialog);
}

void Window::ask_where(const std::string& title, const std::string& name, std::function<void(Window&, const std::string& path)> then) {
    struct Request {
        GtkWidget* window;
        std::function<void(Window&, const std::string&)> then;
    };
    GtkFileDialog* dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, title.c_str());
    gtk_file_dialog_set_initial_name(dialog, name.c_str());
    gtk_file_dialog_save(
        dialog, GTK_WINDOW(window_), nullptr,
        [](GObject* source, GAsyncResult* result, gpointer p) {
            const std::unique_ptr<Request> r(static_cast<Request*>(p));
            GError* error = nullptr;
            GFile* f = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, &error);
            const std::string path = chosen(f, error);
            Window* self = Window::of(r->window);
            if (self && !path.empty()) r->then(*self, path);
            g_object_unref(r->window);
        },
        new Request{GTK_WIDGET(g_object_ref(window_)), std::move(then)});
    g_object_unref(dialog);
}

void Window::write(const std::string& content, const std::string& path) {
    GError* failed = nullptr;
    if (g_file_set_contents(path.c_str(), content.data(), static_cast<gssize>(content.size()), &failed)) {
        toast("Saved “" + path.substr(path.find_last_of('/') + 1) + "”");
    } else {
        toast(std::string("The file could not be written: ") + failed->message);
        g_error_free(failed);
    }
}

void Window::save_text(const std::string& title, const std::string& name, std::function<std::string()> text) {
    ask_where(title, name, [text = std::move(text)](Window& w, const std::string& path) { w.write(text(), path); });
}

void Window::export_xyz(bool all) {
    if (!doc_) return;
    const auto d = doc_;
    int s = viewer_.sequence();
    if (all) {
        if (d->sequences.empty()) {
            toast("The file has a single geometry.");
            return;
        }
        if (s < 0) s = 0;
        save_text("Export Every Geometry as XYZ", stem() + "-all.xyz", [d, s] { return write_xyz(*d, d->sequences[static_cast<std::size_t>(s)]); });
        return;
    }
    const std::vector<Vec3> p = s >= 0 ? d->sequences[static_cast<std::size_t>(s)].frames[static_cast<std::size_t>(viewer_.frame())].positions : d->positions;
    const std::string label = s >= 0 ? d->title + ", " + d->sequences[static_cast<std::size_t>(s)].frames[static_cast<std::size_t>(viewer_.frame())].label : d->title;
    save_text("Export the Geometry as XYZ", stem() + ".xyz", [d, p, label] { return write_xyz(*d, p, label); });
}

void Window::export_cube() {
    if (!field_ || !choice_) {
        toast("Choose an orbital or a density first.");
        return;
    }
    const auto f = field_;
    const auto paint = paint_;
    const auto d = doc_;
    const FieldChoice c = *choice_;
    save_text("Export as Cube File", stem() + ".cube", [=] {
        Box box = f->survey.region(f->field->measure == Field::Measure::square ? 2e-3 : 1e-4);
        for (const Vec3& p : d->positions) box.add(p);
        box.grow(1.5);
        const Vec3 s = box.size();
        const Grid g = Grid::over(box, std::cbrt(s.x * s.y * s.z / (paint ? 60000 : 500000)));
        const int number = c.kind == FieldKind::orbital ? d->orbitals.sets[static_cast<std::size_t>(c.a)].orbitals[static_cast<std::size_t>(c.b)].number : 0;
        return write_cube(*d, d->positions, g, (paint ? *paint : *f->field).sample(g), field_title(*d, c), number);
    });
}

void Window::export_obj() {
    const std::shared_ptr<const Surface> s = viewer_.surface();
    if (!s) {
        toast("There is no surface to export.");
        return;
    }
    const Palette p = palettes()[static_cast<std::size_t>(app_.style.palette)];
    const bool swap = app_.style.swap_colours;
    const double range = choice_ && choice_->kind == FieldKind::potential ? paint_range_ : 0;
    save_text("Export the Surface as OBJ", stem() + ".obj", [=] {
        return write_obj({{"positive", &s->positive, swap ? p.negative : p.positive}, {"negative", &s->negative, swap ? p.positive : p.negative}}, range);
    });
}

// ------------------------------------------------------------------------------------- pictures

void Window::copy_picture() {
    if (!renderer_ || !doc_) return;
    gtk_gl_area_make_current(GTK_GL_AREA(view_));
    const int s = gtk_widget_get_scale_factor(view_) * 2;
    const Viewport& v = viewer_.viewport();
    GdkTexture* t = texture_of(renderer_->picture(viewer_, static_cast<int>(v.free_width()) * s, static_cast<int>(v.free_height()) * s, false, renderer_->software() ? 8 : 32));
    gdk_clipboard_set_texture(gtk_widget_get_clipboard(window_), t);
    g_object_unref(t);
    toast("Copied the picture");
    request();
}

void Window::save_picture() {
    if (!renderer_ || !doc_) return;
    // the format, the size, then where
    AdwDialog* dialog = adw_dialog_new();
    adw_dialog_set_title(dialog, "Save Picture");
    adw_dialog_set_content_width(dialog, 420);
    struct Form {
        double screen_ratio, screen_height;
        GtkWidget *format, *rendering, *shape, *size, *clear;
        static guint chosen(GtkWidget* row) { return adw_combo_row_get_selected(ADW_COMBO_ROW(row)); }
        PictureOptions options() const {
            static const double heights[] = {0, 1080, 2160, 3600}, widths[] = {84, 174, 254};
            PictureOptions o;
            o.format = static_cast<PictureFormat>(std::min(chosen(format), 2u));
            o.ray = chosen(rendering) == 1;
            const double ratios[] = {screen_ratio, 1, 4.0 / 3, 3.0 / 2, 16.0 / 9}, ratio = ratios[std::min(chosen(shape), 4u)];
            const guint k = chosen(size);
            const double height = is_drawing() || k == 0 ? screen_height : heights[std::min(k, 3u)];
            o.width = std::max(1, static_cast<int>(std::lround(height * ratio)));
            o.height = std::max(1, static_cast<int>(height));
            if (is_drawing()) o.millimetres = widths[std::min(k, 2u)];
            return o;
        }
        // areas and lines: sharp at every size
        bool is_drawing() const { return chosen(format) != 0 && chosen(rendering) == 0; }
        static void fill(GtkWidget* row, const std::vector<std::string>& names, guint selected) {
            GtkStringList* list = gtk_string_list_new(nullptr);
            for (const std::string& n : names) gtk_string_list_append(list, n.c_str());
            adw_combo_row_set_model(ADW_COMBO_ROW(row), G_LIST_MODEL(list));
            g_object_unref(list);
            adw_combo_row_set_selected(ADW_COMBO_ROW(row), std::min(selected, static_cast<guint>(names.size() - 1)));
        }
        // the sizes follow the shape, and are centimetres for a drawing
        void name_sizes(guint selected) const {
            const PictureOptions o = options();
            const double ratio = static_cast<double>(o.width) / o.height;
            std::vector<std::string> names;
            if (is_drawing()) {
                for (const auto& [name, w] : {std::pair{"One column", 8.4}, {"Two columns", 17.4}, {"Slide", 25.4}}) names.push_back(std::string(name) + "  –  " + pretty(w, 1) + " × " + pretty(w / ratio, 1) + " cm");
            } else {
                for (const auto& [name, h] : {std::pair{"Screen", screen_height}, {"Full HD", 1080.0}, {"4K", 2160.0}, {"Print", 3600.0}})
                    names.push_back(std::string(name) + "  –  " + std::to_string(std::lround(h * ratio)) + " × " + std::to_string(std::lround(h)));
            }
            fill(size, names, selected);
        }
    };
    const Viewport& v = viewer_.viewport();
    auto form = std::make_shared<Form>();
    form->screen_ratio = v.free_width() / v.free_height();
    form->screen_height = v.free_height() * gtk_widget_get_scale_factor(view_);
    GtkWidget* group = adw_preferences_group_new();
    const auto choice = [&](const char* title) {
        GtkWidget* row = adw_combo_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
        adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), row);
        return row;
    };
    form->format = choice("Format");
    form->rendering = choice("Rendering");
    form->shape = choice("Shape");
    form->size = choice("Size");
    Form::fill(form->format, {"PNG", "PDF", "SVG"}, 0);
    Form::fill(form->rendering, {"Draw (fast)", "Ray (slow)"}, 0);
    Form::fill(form->shape, {"As on the screen", "Square", "4 : 3", "3 : 2", "16 : 9"}, 0);
    form->name_sizes(2);
    ui::on_notify(form->format, "selected", [form] {
        const bool png = Form::chosen(form->format) == 0;
        Form::fill(form->rendering, {png ? "Draw (fast)" : "Vector", "Ray (slow)"}, Form::chosen(form->rendering));
        form->name_sizes(form->is_drawing() ? 1 : 2);
    });
    ui::on_notify(form->rendering, "selected", [form] { form->name_sizes(form->is_drawing() ? 1 : 2); });
    ui::on_notify(form->shape, "selected", [form] { form->name_sizes(Form::chosen(form->size)); });
    form->clear = adw_switch_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(form->clear), "Transparent background");
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), form->clear);
    GtkWidget* save = gtk_button_new_with_label("Save…");
    for (const char* c : {"suggested-action", "pill"}) gtk_widget_add_css_class(save, c);
    gtk_widget_set_halign(save, GTK_ALIGN_CENTER);
    GtkWidget* content = ui::column(18, {group, save});
    for (auto set : {gtk_widget_set_margin_start, gtk_widget_set_margin_end, gtk_widget_set_margin_bottom, gtk_widget_set_margin_top}) set(content, 18);
    GtkWidget* view = adw_toolbar_view_new();
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), adw_header_bar_new());
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), content);
    adw_dialog_set_child(dialog, view);
    adw_dialog_set_default_widget(dialog, save);
    ui::on(save, "clicked", [this, dialog, form] {
        const PictureOptions options = form->options();
        const bool transparent = adw_switch_row_get_active(ADW_SWITCH_ROW(form->clear));
        adw_dialog_close(dialog);
        save_picture_as(options, transparent);
    });
    adw_dialog_present(dialog, window_);
}

void Window::end_picture_note() {
    if (!picture_note_) return;
    adw_toast_dismiss(picture_note_);
    g_clear_object(&picture_note_);
}

void Window::save_picture_as(const PictureOptions& options, bool transparent) {
    static const char* const endings[] = {".png", ".pdf", ".svg"};
    const std::string name = stem() + endings[static_cast<int>(options.format)];
    if (!options.ray && options.format == PictureFormat::png) {   // at once, by the graphics card
        save_text("Save Picture", name, [this, options, transparent] {
            gtk_gl_area_make_current(GTK_GL_AREA(view_));
            int largest = 4096;
            glGetIntegerv(GL_MAX_TEXTURE_SIZE, &largest);
            const double shrink = std::min(1.0, static_cast<double>(largest) / std::max(options.width, options.height));
            const Image im = renderer_->picture(viewer_, std::max(1, static_cast<int>(options.width * shrink)), std::max(1, static_cast<int>(options.height * shrink)), transparent, renderer_->software() ? 12 : 32);
            request();
            return write_png(im, options.dots_per_inch);
        });
        return;
    }
    const auto scene = std::make_shared<const Scene>(freeze(viewer_, static_cast<double>(options.width) / options.height, transparent));
    ask_where("Save Picture", name, [options, scene](Window& w, const std::string& path) {
        // in the background; the view can be used meanwhile
        w.end_picture_note();
        w.picture_note_ = adw_toast_new("Making the picture …");
        g_object_ref(w.picture_note_);
        adw_toast_set_timeout(w.picture_note_, 0);
        adw_toast_set_button_label(w.picture_note_, "Stop");
        g_signal_connect(w.picture_note_, "button-clicked", G_CALLBACK(+[](AdwToast*, gpointer window) {
            if (Window* self = Window::of(window)) self->picture_work_.cancel();
        }), w.window_);
        adw_toast_overlay_add_toast(ADW_TOAST_OVERLAY(w.toasts_), w.picture_note_);
        const auto content = std::make_shared<std::string>();
        w.picture_work_.run([=](const Task& task) { *content = export_picture(*scene, options, &task); },
                            [&w, content, path](const std::string& error) {
                                w.end_picture_note();
                                if (error.empty()) w.write(*content, path);
                                else w.toast("The picture could not be made: " + error);
                            });
    });
}
