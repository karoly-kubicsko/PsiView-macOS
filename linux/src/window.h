// A window: the 3D view over its whole area, and the controls on panes of glass above it.
#pragma once

#include <adwaita.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "application.h"
#include "charts.h"
#include "gl_renderer.h"
#include "psiview/analysis.h"
#include "psiview/export.h"
#include "psiview/viewer.h"
#include "ui.h"
#include "worker.h"

class Window {
public:
    explicit Window(Application& app);
    void present() { gtk_window_present(GTK_WINDOW(window_)); }
    void open(const std::string& path, const std::string& show = "");
    void show_document(std::shared_ptr<const psiview::Document> d, const std::string& show = "");
    static Window* of(gpointer window);   // of a GtkWindow; null once it is closed
    void when_opened(const Options& o) { pending_ = o; }   // the options of the command line, for the first file
    void welcome();

private:
    ~Window();

    // ---- window.cpp: the frame, the 3D view, the pointer and the keys
    void build();
    void add_glass(GtkWidget* w, float corner);
    void build_header();
    void build_playback();
    void build_measurement();
    void build_welcome();
    void connect_view();
    void add_actions();
    bool render();
    void tick();
    void request();                   // a new picture is needed
    void layout();                    // tells the viewer which part of the view is free
    std::vector<GlassPane> panes();
    double now() const { return static_cast<double>(g_get_monotonic_time()) / 1e6; }
    void set_welcome(bool on);
    void toast(const std::string& message);
    void update_measurement();
    void update_playback();
    void style_changed();
    void appearance_changed();
    void step(int by);                // the next geometry, mode or orbital

    // ---- side_panel.cpp
    void build_side_panel();
    void fill_side_panel();
    void set_page(int page);
    GtkWidget* molecule_page();
    GtkWidget* orbitals_page();
    GtkWidget* motion_page();
    void fill_molecule();
    void fill_orbitals();
    void fill_motion();
    void set_orbital_set(int set);
    void show_sequence(int sequence, double position);
    void show_mode(int mode);

    // ---- inspector.cpp
    void build_inspector();
    void sync_inspector();
    void show_field(std::optional<psiview::FieldChoice> choice);
    void compute_surface(bool quick);
    void compute_slice();
    void level_moved(double exponent);
    void set_level(double level);
    void update_surface_text();

    // ---- files.cpp
    void apply(const Options& o);
    void choose_file();
    void save_picture();
    void save_picture_as(const psiview::PictureOptions& options, bool transparent);
    void end_picture_note();
    void copy_picture();
    void export_xyz(bool all);
    void export_cube();
    void export_obj();
    void ask_where(const std::string& title, const std::string& name, std::function<void(Window&, const std::string& path)> then);
    void write(const std::string& content, const std::string& path);
    void save_text(const std::string& title, const std::string& name, std::function<std::string()> text);
    std::string stem() const;

    Application& app_;
    std::optional<Options> pending_;
    GtkWidget* window_ = nullptr;
    GtkWidget* toasts_ = nullptr;
    AdwToast* picture_note_ = nullptr;   // while a picture is being made
    GtkWidget* overlay_ = nullptr;
    GtkWidget* view_ = nullptr;       // the GtkGLArea
    std::unique_ptr<GLRenderer> renderer_;
    bool more_pictures_ = false, moving_ = false;
    std::uint64_t seen_ = 0;
    guint tick_ = 0;
    int still_ = 0;

    struct Glass {
        GtkWidget* widget;
        float corner;
    };
    std::vector<Glass> glass_;

    psiview::Viewer viewer_;
    std::shared_ptr<const psiview::Document> doc_;

    // the header
    GtkWidget *title_ = nullptr, *subtitle_ = nullptr, *side_button_ = nullptr, *inspector_button_ = nullptr;
    // the panels
    GtkWidget *side_ = nullptr, *side_pane_ = nullptr, *inspector_ = nullptr, *inspector_pane_ = nullptr, *header_ = nullptr;
    std::unique_ptr<ui::Capsule> pages_;
    GtkWidget* stack_ = nullptr;
    int page_ = 0;

    // molecule
    GtkWidget *about_ = nullptr, *warnings_ = nullptr;
    std::unique_ptr<ui::List> atoms_;
    GtkWidget *atoms_title_ = nullptr, *nucleus_ = nullptr, *nucleus_group_ = nullptr;
    // orbitals
    std::unique_ptr<ui::Choice> sets_;
    std::unique_ptr<LevelDiagram> levels_;
    std::unique_ptr<ui::List> orbitals_;
    GtkWidget *orbitals_box_ = nullptr, *sets_row_ = nullptr, *fields_box_ = nullptr, *no_orbitals_ = nullptr, *levels_group_ = nullptr, *set_note_ = nullptr;
    std::vector<std::pair<GtkWidget*, psiview::FieldChoice>> field_buttons_;
    int set_ = 0;
    // motion
    std::unique_ptr<ui::Choice> sequences_;
    std::unique_ptr<EnergyChart> energies_;
    std::unique_ptr<SpectrumChart> spectrum_;
    std::unique_ptr<ui::List> modes_;
    GtkWidget *sequence_group_ = nullptr, *sequence_title_ = nullptr, *modes_group_ = nullptr, *no_motion_ = nullptr;

    // the surface
    Worker loading_, surface_work_, slice_work_, picture_work_;
    std::optional<psiview::FieldChoice> choice_;
    std::shared_ptr<const psiview::SampledField> field_;
    std::shared_ptr<const psiview::Field> paint_;
    double level_ = 0.05;
    double kept_level_ = 0;           // chosen by hand for the orbitals; 0: automatic
    double wanted_level_ = 0;         // for the next field only (from the command line)
    double paint_range_ = 0.05;
    guint finer_ = 0;
    bool slice_on_ = false;
    int slice_choice_ = 0;
    double slice_offset_ = 0;
    std::unique_ptr<ui::Slider> level_slider_, opacity_, paint_slider_, slice_slider_, atom_size_, bond_size_;
    std::unique_ptr<ui::Capsule> look_, representation_;
    std::unique_ptr<ui::Choice> labels_, background_, slice_plane_, representation_choice_;
    std::unique_ptr<ui::Switch> slice_switch_, bond_lengths_, hydrogens_, multiple_bonds_, perspective_, depth_cue_, occlusion_, outlines_, axes_;
    std::vector<GtkWidget*> palette_buttons_;
    GtkWidget *surface_group_ = nullptr, *slice_group_ = nullptr, *level_entry_ = nullptr, *surface_text_ = nullptr, *opacity_row_ = nullptr, *palette_row_ = nullptr, *paint_row_ = nullptr, *paint_text_ = nullptr;
    GtkWidget *spinner_ = nullptr, *slice_rows_ = nullptr, *slice_note_ = nullptr;
    bool syncing_ = false;

    // playing and measuring
    GtkWidget *playback_ = nullptr, *play_button_ = nullptr, *play_label_ = nullptr, *amplitude_box_ = nullptr, *speed_box_ = nullptr, *arrows_button_ = nullptr;
    std::unique_ptr<ui::Slider> position_, amplitude_, speed_;
    GtkWidget *measurement_ = nullptr, *measurement_text_ = nullptr, *keep_button_ = nullptr;
    GtkWidget *welcome_box_ = nullptr;
    bool welcome_ = false;
    double drag_x_ = 0, drag_y_ = 0, pointer_x_ = 0, pointer_y_ = 0, pinch_ = 1;
    guint drag_button_ = 0;
    double clicked_beside_ = -1;      // when, for double clicks
};
