// What a window shows and how it answers to the pointer and the clock: the same on every platform.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "psiview/camera.h"
#include "psiview/chemistry.h"
#include "psiview/document.h"
#include "psiview/slice.h"
#include "psiview/surface.h"
#include "psiview_types.h"

namespace psiview {

enum class Representation { ball_and_stick, sticks, spheres, lines, hidden };
enum class LabelKind { none, elements, numbered, charges };
enum class Background { automatic, white, black, studio };
enum class SurfaceLook { glass, solid, mesh };

struct Palette {
    const char* name;
    Colour positive, negative;
};
// ΨLab's blue and red first; pairs that people with colour-blindness can tell apart among the others.
const std::vector<Palette>& palettes();

struct Style {
    Representation representation = Representation::ball_and_stick;
    LabelKind labels = LabelKind::none;
    bool bond_lengths = false;
    bool hydrogens = true;
    bool multiple_bonds = true;
    double atom_scale = 1, bond_scale = 1;

    Background background = Background::automatic;
    bool dark = false;              // the appearance of the window, for the automatic background
    bool perspective = true;
    bool depth_cue = true;
    bool occlusion = true;          // soft shadows where parts come close
    bool outlines = false;
    bool axes = false;

    SurfaceLook surface = SurfaceLook::glass;
    double opacity = 0.5;           // of glass surfaces
    int palette = 0;
    bool swap_colours = false;      // the sign of an orbital is arbitrary
};

// A surface as it is drawn: the mesh with its colour, or a colour per vertex.
struct SurfaceLayer {
    std::shared_ptr<const Mesh> mesh;
    std::vector<std::uint8_t> colours;   // 4 per vertex, only for painted surfaces
    pv_surface_uniforms look{};
    std::uint64_t version = 0;           // of the mesh and its colours: upload when it changes
};

class Viewer {
public:
    Viewer();

    // ---- the document
    void set_document(std::shared_ptr<const Document> d);
    const std::shared_ptr<const Document>& document() const { return doc_; }

    const Style& style() const { return style_; }
    void set_style(const Style& s);
    bool dark_background() const;

    // ---- geometries: a sequence plays through its frames; `position` runs from 0 to the last one
    void show_molecule();                                    // the geometry of the document
    void show_frame(int sequence, double position, bool glide = true);
    void play_sequence(bool on);
    void set_speed(double frames_per_second) { speed_ = clamp(frames_per_second, 0.2, 60); }
    double speed() const { return speed_; }
    int sequence() const { return sequence_; }
    double position() const { return position_; }
    int frame() const { return static_cast<int>(position_ + 0.5); }

    // ---- normal modes
    void show_mode(int mode);                                // -1: none
    void play_mode(bool on);
    void set_amplitude(double a);
    void set_arrows(bool on);
    int mode() const { return mode_; }
    double amplitude() const { return amplitude_; }
    bool arrows() const { return arrows_; }
    bool playing() const { return playing_; }

    // ---- surfaces and slice
    // `paint_range`: the value drawn in the full colour, for a painted surface.
    void set_surface(std::shared_ptr<const Surface> s, double paint_range = 0);
    void set_paint_range(double r);
    void set_slice(std::shared_ptr<const Slice> s, const SliceStyle& style);
    void clear_slice();
    const std::shared_ptr<const Surface>& surface() const { return surface_; }
    // A plane through the molecule: 0 ... 2 spanned by the principal axes 1-2, 1-3, 2-3; 3: through three picked
    // atoms. `offset` along the normal (bohr).
    SlicePlane slice_plane(int choice, double offset) const;
    std::string plane_name(int choice) const;
    void face_slice();                                       // looks at the slice from the front

    // ---- the camera and the pointer (points from the upper left corner)
    void set_viewport(const Viewport& v);
    const Viewport& viewport() const { return view_; }
    void press(double x, double y);
    void drag(double x, double y, double now);               // turns
    void drag_move(double x, double y);                      // moves the picture
    void drag_roll(double x, double y);                      // turns in the plane of the screen
    void release(double now);
    void zoom(double factor);
    void turn(double right, double down);                    // by keys, in radians
    void reset_view(bool animate = true);
    void look_along(int axis, bool from_behind = false);     // 0 ... 2: along x, y, z of the coordinates
    void set_turning(bool on) { turning_ = on; }             // slowly about the vertical
    bool turning() const { return turning_; }
    Camera& camera() { return camera_; }
    const Camera& camera() const { return camera_; }

    // ---- picking and measuring
    int atom_at(double x, double y) const;                   // -1: none
    void click(double x, double y);                          // picks up to four atoms, as ΨLab
    void hover(double x, double y);
    void select(std::vector<int> atoms);
    const std::vector<int>& selection() const { return selection_; }
    std::string measurement() const;                         // of the picked atoms; "" without any
    void keep_measurement();
    void clear_measurements();
    std::size_t kept_measurements() const { return kept_.size(); }

    // ---- time: true while the picture changes by itself
    bool advance(double now);

    // ---- what is to be drawn
    void update();                                           // brings the lists below up to date
    const std::vector<pv_sphere>& spheres() const { return spheres_; }
    const std::vector<pv_cylinder>& cylinders() const { return cylinders_; }
    const std::vector<pv_vertex>& vertices() const { return vertices_; }
    const std::vector<int>& sphere_atoms() const { return sphere_atoms_; }     // which atom a sphere is
    const std::vector<int>& cylinder_bonds() const { return cylinder_bonds_; } // which bond a bar belongs to; -1: a measurement, -2: an arrow
    const std::vector<pv_sphere>& halos() const { return halos_; }     // translucent, over the rest
    const std::vector<SurfaceLayer>& layers() const { return layers_; }
    const Image& slice_image() const { return slice_image_; }
    const std::optional<SlicePlane>& slice_place() const { return slice_place_; }
    const std::shared_ptr<const Slice>& slice() const { return slice_; }
    const SliceStyle& slice_style() const { return slice_style_; }
    std::uint64_t geometry_version() const { return geometry_version_; }
    std::uint64_t slice_version() const { return slice_version_; }
    // Changes with everything that is visible: a new picture is needed.
    std::uint64_t picture_version() const { return picture_version_; }
    std::vector<pv_label> labels() const;                    // for the present camera
    std::vector<pv_line> lines() const;
    // `picture`: 0 ... of a series that is averaged (each is shifted by a part of a pixel).
    pv_uniforms uniforms(double pixels_wide, double pixels_high, bool zero_to_one, int picture, bool transparent = false) const;

    const std::vector<Vec3>& positions() const { return shown_; }      // of the geometry on the screen

private:
    void changed() { ++picture_version_; }
    void rebuild() { stale_ = true; changed(); }
    void base_changed();
    bool at_calculation() const;
    void set_layers();
    std::vector<int> visible_atoms() const;
    double radius_of(int Z) const;
    void add_bar(const Vec3& a, const Vec3& b, double radius, const Colour& ca, const Colour& cb, float tag, float glow = 0);
    void add_dashes(const Vec3& a, const Vec3& b);
    void add_arrow(const Vec3& from, const Vec3& to);
    void bounds(Vec3& centre, double& radius) const;
    ViewState starting_view() const;
    std::string measure(const std::vector<int>& atoms, bool names) const;

    std::shared_ptr<const Document> doc_;
    Style style_;
    Camera camera_;
    Viewport view_;

    std::vector<Vec3> base_;                                 // the geometry chosen (of a mode: the equilibrium)
    std::vector<Vec3> shown_;                                // with the vibration, or on the way to `base_`
    std::vector<Vec3> glide_from_;
    double glide_begin_ = -1;
    bool gliding_ = false;

    int sequence_ = -1, mode_ = -1;
    double position_ = 0, speed_ = 4, amplitude_ = 1;
    bool playing_ = false, arrows_ = true, turning_ = false;
    double last_ = -1, phase_ = 0, hold_ = 0;

    std::shared_ptr<const Surface> surface_;
    double paint_range_ = 0;
    std::shared_ptr<const Slice> slice_;
    SliceStyle slice_style_;
    std::optional<SlicePlane> slice_place_;
    Image slice_image_;

    std::vector<int> selection_;
    std::vector<std::vector<int>> kept_;
    int hovered_ = -1;

    double px_ = 0, py_ = 0, last_move_ = -1;
    bool touched_ = false, fitted_ = false;

    bool stale_ = true;
    std::uint64_t geometry_version_ = 1, slice_version_ = 1, picture_version_ = 1, layer_counter_ = 1;
    std::vector<pv_sphere> spheres_, halos_;
    std::vector<pv_cylinder> cylinders_;
    std::vector<pv_vertex> vertices_;
    std::vector<int> sphere_atoms_, cylinder_bonds_;
    std::vector<SurfaceLayer> layers_;
};

}  // namespace psiview
