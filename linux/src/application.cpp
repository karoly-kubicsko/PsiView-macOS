#include "application.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <iterator>

#include "psiview/readers.h"
#include "psiview/text.h"
#include "style.h"
#include "window.h"

using namespace psiview;

namespace {

// The share folders to look in: next to the program (which may be unpacked anywhere), then those of the system
std::vector<std::string> share_folders() {
    std::vector<std::string> out;
    if (char* exe = g_file_read_link("/proc/self/exe", nullptr)) {
        char *bin = g_path_get_dirname(exe), *prefix = g_path_get_dirname(bin);
        out.push_back(std::string(prefix) + "/share");
        g_free(prefix);
        g_free(bin);
        g_free(exe);
    }
    for (const char* const* d = g_get_system_data_dirs(); *d; ++d) out.emplace_back(*d);
    return out;
}

std::string settings_path() {
    char* p = g_build_filename(g_get_user_config_dir(), "psiview", "settings.ini", nullptr);
    const std::string s = p;
    g_free(p);
    return s;
}

}  // namespace

Application::Application() {
    app_ = adw_application_new("org.psilab.PsiView", static_cast<GApplicationFlags>(G_APPLICATION_HANDLES_OPEN | G_APPLICATION_NON_UNIQUE));
    // the examples where they are installed, or in the source tree
    std::vector<std::string> folders = share_folders();
    for (std::string& f : folders) f += "/psiview/examples";
    folders.emplace_back(PSIVIEW_EXAMPLES_SOURCE);
    for (const std::string& folder : folders) {
        std::ifstream in(folder + "/index.json");
        if (!in) continue;
        try {
            for (const auto& e : nlohmann::json::parse(std::string(std::istreambuf_iterator<char>(in), {})))
                examples_.push_back({e.at("file"), e.at("title"), e.at("about"), e.at("show")});
            examples_folder_ = folder;
            break;
        } catch (const std::exception& e) {
            g_warning("%s/index.json: %s", folder.c_str(), e.what());
            examples_.clear();
        }
    }
}

Application::~Application() {
    Worker::finish_all();
    g_object_unref(app_);
}

void Application::load() {
    GKeyFile* k = g_key_file_new();
    if (g_key_file_load_from_file(k, settings_path().c_str(), G_KEY_FILE_NONE, nullptr)) {
        const auto integer = [&](const char* group, const char* name, int fallback, int last) {
            GError* e = nullptr;
            const int v = g_key_file_get_integer(k, group, name, &e);
            if (e) {
                g_error_free(e);
                return fallback;
            }
            return std::max(0, std::min(v, last));
        };
        const auto flag = [&](const char* group, const char* name, bool fallback) { return integer(group, name, fallback, 1) != 0; };
        const auto number = [&](const char* name, double fallback, double lo, double hi) {
            GError* e = nullptr;
            const double v = g_key_file_get_double(k, "style", name, &e);
            if (e) {
                g_error_free(e);
                return fallback;
            }
            return clamp(v, lo, hi);
        };
        style.representation = static_cast<Representation>(integer("style", "representation", 0, 4));
        style.labels = static_cast<LabelKind>(integer("style", "labels", 0, 3));
        style.background = static_cast<Background>(integer("style", "background", 0, 3));
        style.surface = static_cast<SurfaceLook>(integer("style", "surface", 0, 2));
        style.palette = integer("style", "palette", 0, static_cast<int>(palettes().size()) - 1);
        style.bond_lengths = flag("style", "bond-lengths", style.bond_lengths);
        style.hydrogens = flag("style", "hydrogens", style.hydrogens);
        style.multiple_bonds = flag("style", "multiple-bonds", style.multiple_bonds);
        style.perspective = flag("style", "perspective", style.perspective);
        style.depth_cue = flag("style", "depth-cue", style.depth_cue);
        style.occlusion = flag("style", "shadows", style.occlusion);
        style.outlines = flag("style", "outlines", style.outlines);
        style.axes = flag("style", "axes", style.axes);
        style.atom_scale = number("atom-scale", 1, 0.4, 2);
        style.bond_scale = number("bond-scale", 1, 0.4, 2);
        style.opacity = number("opacity", 0.5, 0.1, 1);
        appearance = integer("window", "appearance", 0, 2);
        side_panel = flag("window", "side-panel", true);
        inspector = flag("window", "inspector", true);
    }
    g_key_file_free(k);
}

void Application::save() {
    GKeyFile* k = g_key_file_new();
    // what is still as the command line set it is written as it was before
    const auto kept = [](auto now, auto started, auto stored) { return now == started ? stored : now; };
    const auto integer = [&](const char* name, auto Style::*member) { g_key_file_set_integer(k, "style", name, static_cast<int>(kept(style.*member, started_.*member, stored_.*member))); };
    const auto number = [&](const char* name, double Style::*member) { g_key_file_set_double(k, "style", name, kept(style.*member, started_.*member, stored_.*member)); };
    integer("representation", &Style::representation);
    integer("labels", &Style::labels);
    integer("background", &Style::background);
    integer("surface", &Style::surface);
    integer("palette", &Style::palette);
    integer("bond-lengths", &Style::bond_lengths);
    integer("hydrogens", &Style::hydrogens);
    integer("multiple-bonds", &Style::multiple_bonds);
    integer("perspective", &Style::perspective);
    integer("depth-cue", &Style::depth_cue);
    integer("shadows", &Style::occlusion);
    integer("outlines", &Style::outlines);
    integer("axes", &Style::axes);
    number("atom-scale", &Style::atom_scale);
    number("bond-scale", &Style::bond_scale);
    number("opacity", &Style::opacity);
    g_key_file_set_integer(k, "window", "appearance", kept(appearance, started_appearance_, stored_appearance_));
    g_key_file_set_integer(k, "window", "side-panel", side_panel);
    g_key_file_set_integer(k, "window", "inspector", inspector);
    const std::string path = settings_path();
    char* folder = g_path_get_dirname(path.c_str());
    g_mkdir_with_parents(folder, 0755);
    g_free(folder);
    g_key_file_save_to_file(k, path.c_str(), nullptr);
    g_key_file_free(k);
}

void Application::set_appearance(int a) {
    appearance = a;
    adw_style_manager_set_color_scheme(adw_style_manager_get_default(), a == 1 ? ADW_COLOR_SCHEME_FORCE_LIGHT : (a == 2 ? ADW_COLOR_SCHEME_FORCE_DARK : ADW_COLOR_SCHEME_DEFAULT));
    save();
}

void Application::startup() {
    load();
    // the options of the command line are for this run only
    stored_ = style;
    stored_appearance_ = appearance;
    for (const auto& change : options_.style_changes) change(style);
    if (options_.appearance == "light") appearance = 1;
    if (options_.appearance == "dark") appearance = 2;
    started_ = style;
    started_appearance_ = appearance;
    adw_style_manager_set_color_scheme(adw_style_manager_get_default(), appearance == 1 ? ADW_COLOR_SCHEME_FORCE_LIGHT : (appearance == 2 ? ADW_COLOR_SCHEME_FORCE_DARK : ADW_COLOR_SCHEME_DEFAULT));
    GtkCssProvider* css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, kStyle);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    GtkIconTheme* icons = gtk_icon_theme_get_for_display(gdk_display_get_default());
    gtk_icon_theme_add_search_path(icons, (share_folders().front() + "/icons").c_str());
    gtk_icon_theme_add_search_path(icons, PSIVIEW_ICONS_SOURCE);
    gtk_window_set_default_icon_name("org.psilab.PsiView");

    const auto keys = [&](const char* action, const std::vector<const char*>& accelerators) {
        std::vector<const char*> list = accelerators;
        list.push_back(nullptr);
        gtk_application_set_accels_for_action(GTK_APPLICATION(app_), action, list.data());
    };
    keys("app.new-window", {"<Control>n"});
    keys("app.quit", {"<Control>q"});
    keys("window.close", {"<Control>w"});
    keys("win.open", {"<Control>o"});
    keys("win.save-picture", {"<Control>s"});
    keys("win.copy-picture", {"<Control><Shift>c"});
    keys("win.reset-view", {"<Control>0"});
    keys("win.side-panel", {"F9"});
    keys("win.inspector", {"<Shift>F9"});   // F10 is the main menu
    keys("win.page(0)", {"<Control>1"});
    keys("win.page(1)", {"<Control>2"});
    keys("win.page(2)", {"<Control>3"});
    keys("win.show-help-overlay", {"<Control>question", "F1"});

    GSimpleAction* fresh = g_simple_action_new("new-window", nullptr);
    g_signal_connect(fresh, "activate", G_CALLBACK(+[](GSimpleAction*, GVariant*, Application* self) { self->open_window(""); }), this);
    g_action_map_add_action(G_ACTION_MAP(app_), G_ACTION(fresh));
    g_object_unref(fresh);
    GSimpleAction* quit = g_simple_action_new("quit", nullptr);
    g_signal_connect_swapped(quit, "activate", G_CALLBACK(g_application_quit), app_);
    g_action_map_add_action(G_ACTION_MAP(app_), G_ACTION(quit));
    g_object_unref(quit);
}

void Application::open_window(const std::string& path) {
    auto* w = new Window(*this);   // deleted with its GtkWindow
    if (path.empty()) w->welcome();
    else w->open(path, options_used_ ? "" : options_.show);
    w->present();
    if (!options_used_) {
        options_used_ = true;
        if (!path.empty()) w->when_opened(options_);
    }
}

int Application::run(int argc, char** argv, const Options& options) {
    options_ = options;
    g_signal_connect(app_, "startup", G_CALLBACK(+[](GApplication*, Application* self) { self->startup(); }), this);
    g_signal_connect(app_, "activate", G_CALLBACK(+[](GApplication*, Application* self) { self->open_window(""); }), this);
    g_signal_connect(app_, "open", G_CALLBACK(+[](GApplication*, GFile** files, int n, const char*, Application* self) {
                         for (int k = 0; k < n; ++k)
                             if (char* path = g_file_get_path(files[k])) {
                                 self->open_window(path);
                                 g_free(path);
                             }
                     }),
                     this);
    // the options are read already: GTK gets the files only
    std::vector<char*> rest{argv[0]};
    std::vector<std::string> files = options.files;
    for (std::string& f : files) rest.push_back(f.data());
    rest.push_back(nullptr);
    (void)argc;
    return g_application_run(G_APPLICATION(app_), static_cast<int>(rest.size()) - 1, rest.data());
}
