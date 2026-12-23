/*
 * The C interface of ΨView's core, for Swift (and any other language).
 *
 * Objects are opaque; every pv_..._create, _open, _read has a pv_..._free. Texts are UTF-8; those returned as char* are
 * released with pv_string_free. A function that can fail returns NULL and, if `error` is given, a message for the user.
 *
 * Threads: documents, fields, surfaces and slices never change once they exist and may be used from any thread; making
 * them can take a while and is meant for a background thread. A viewer belongs to one thread (the main thread).
 */
#ifndef PSIVIEW_C_H
#define PSIVIEW_C_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "psiview_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct pv_document pv_document;
typedef struct pv_task pv_task;
typedef struct pv_field pv_field;
typedef struct pv_surface pv_surface;
typedef struct pv_slice pv_slice;
typedef struct pv_viewer pv_viewer;

void pv_string_free(char* s);
const char* pv_version(void);

/* ---- documents ---------------------------------------------------------------------------------------------------- */

pv_document* pv_document_open(const char* path, char** error);
pv_document* pv_document_read(const char* content, size_t size, const char* name, char** error);
/* The orbitals of a hydrogen-like atom with nuclear charge Z, shells 1 ... `shells`. */
pv_document* pv_document_hydrogen(int Z, int shells);
void pv_document_free(pv_document* d);
/* What the interface shows, as JSON: "title", "name", "format", "program", "level", "formula", "charge", "multiplicity",
 * "atoms" [{"symbol", "Z", "name", "x", "y", "z" (Å), "charge"}], "properties" [[name, value]], "warnings", "sequences"
 * [{"title", "kind", "parameter", "unit", "frames": [{"label", "energy", "parameter"}]}], "modes" [{"wavenumber",
 * "symmetry", "reducedMass", "forceConstant", "irIntensity"}], "orbitalSets" [{"title", "note", "spin", "natural",
 * "orbitals": [{"number", "energy", "occupation", "label", "symmetry"}]}], "basis", "volumes" [{"title", "kind", "signed",
 * "minimum", "maximum"}], "fields": the kinds of fields (below) the file has besides single orbitals and volumes. */
char* pv_document_json(const pv_document* d);
/* The file extensions ΨView opens, separated by blanks. */
const char* pv_file_extensions(void);

/* A geometry as XYZ text: frame `frame` of sequence `sequence` (-1: the molecule; frame -1: every frame). */
char* pv_document_xyz(const pv_document* d, int sequence, int frame);

/* ---- computations ------------------------------------------------------------------------------------------------- */

/* Lets another thread cancel a computation, which then returns NULL without an error. */
pv_task* pv_task_create(void);
void pv_task_cancel(pv_task* t);
bool pv_task_cancelled(const pv_task* t);
/* How far a picture has got (0 ... 1); of other computations always 0. */
double pv_task_progress(const pv_task* t);
void pv_task_free(pv_task* t);

enum {
    PV_FIELD_ORBITAL = 0,    /* a: orbital set, b: orbital (from 0) */
    PV_FIELD_DENSITY = 1,    /* the electron density */
    PV_FIELD_SPIN = 2,       /* the spin density, alpha less beta */
    PV_FIELD_POTENTIAL = 3,  /* the electrostatic potential (E_h/e) */
    PV_FIELD_VOLUME = 4      /* a: volume */
};

/* A function in space, sampled once to know its extent. */
pv_field* pv_field_create(const pv_document* d, int kind, int a, int b, pv_task* task, char** error);
void pv_field_free(pv_field* f);
bool pv_field_signed(const pv_field* f);
double pv_field_largest(const pv_field* f);
/* The share of the density inside the isosurface |f| = level (0 ... 1; NaN: unknown), and the level that encloses a share. */
double pv_field_enclosed(const pv_field* f, double level);
double pv_field_level_for(const pv_field* f, double share);
/* The level the surface is first drawn at. */
double pv_field_default_level(const pv_field* f);

/* The isosurfaces f = +level and f = -level on a grid of at most max_points points (0: 600000), coloured by `paint` if
 * given (NULL: by the sign). */
pv_surface* pv_surface_create(const pv_field* f, double level, int max_points, const pv_field* paint, pv_task* task, char** error);
void pv_surface_free(pv_surface* s);
int pv_surface_triangles(const pv_surface* s);
/* The painted values: least and largest. */
void pv_surface_range(const pv_surface* s, double* low, double* high);
bool pv_surface_cut(const pv_surface* s);
/* What a surface of the field f shows, in words: kind, a and b are those of the field in the interface (a potential is
 * painted on the surface of the density f); `s` may be NULL. */
char* pv_surface_note(const pv_field* f, int kind, int a, int b, double level, const pv_surface* s);

/* The values of a field on a plane of `size` x `size` points: choice 0 ... 2 (principal planes), 3 (three picked atoms). */
pv_slice* pv_slice_create(const pv_field* f, const pv_viewer* v, int choice, double offset, int size, pv_task* task, char** error);
/* The same in two steps: the plane on the main thread (16 numbers), the values on another. */
void pv_slice_plane(const pv_viewer* v, int choice, double offset, double plane[10]);
pv_slice* pv_slice_compute(const pv_field* f, const double plane[10], int size, pv_task* task, char** error);
void pv_slice_free(pv_slice* s);
double pv_slice_largest(const pv_slice* s);
/* Why there is no contour line in it ("": there are some). */
char* pv_slice_note(const pv_slice* s, double level);

/* A field as a Gaussian cube file. */
char* pv_field_cube(const pv_document* d, const pv_field* f, int max_points, const char* title, int orbital, pv_task* task);
/* Surfaces as a Wavefront OBJ file with a colour at every vertex; `paint_range`: of a painted surface, else 0. */
char* pv_surface_obj(const pv_surface* s, int palette, bool swap_colours, double paint_range);

/* ---- the viewer --------------------------------------------------------------------------------------------------- */

typedef struct pv_style {
    int representation;      /* 0 ball and stick, 1 sticks, 2 spheres, 3 lines, 4 hidden */
    int labels;              /* 0 none, 1 elements, 2 elements and numbers, 3 charges */
    int background;          /* 0 as the window, 1 white, 2 black, 3 studio */
    int surface;             /* PV_SURFACE_* */
    int palette;
    bool bond_lengths, hydrogens, multiple_bonds, dark, perspective, depth_cue, occlusion, outlines, axes, swap_colours;
    double atom_scale, bond_scale, opacity;
} pv_style;

pv_viewer* pv_viewer_create(void);
/* Another viewer that shows the same, for a picture of another shape or size. */
pv_viewer* pv_viewer_copy(const pv_viewer* v);
void pv_viewer_free(pv_viewer* v);
/* The viewer keeps the document alive. */
void pv_viewer_set_document(pv_viewer* v, const pv_document* d);
void pv_style_default(pv_style* s);
void pv_viewer_set_style(pv_viewer* v, const pv_style* s);
bool pv_viewer_dark(const pv_viewer* v);
int pv_palette_count(void);
const char* pv_palette_name(int k);
void pv_palette_colours(int k, float positive[3], float negative[3]);
void pv_potential_colour(double t, float rgb[3]);

void pv_viewer_show_molecule(pv_viewer* v);
void pv_viewer_show_frame(pv_viewer* v, int sequence, double position);
void pv_viewer_play_sequence(pv_viewer* v, bool on);
void pv_viewer_set_speed(pv_viewer* v, double frames_per_second);
void pv_viewer_show_mode(pv_viewer* v, int mode);
void pv_viewer_play_mode(pv_viewer* v, bool on);
void pv_viewer_set_amplitude(pv_viewer* v, double a);
void pv_viewer_set_arrows(pv_viewer* v, bool on);
bool pv_viewer_playing(const pv_viewer* v);
int pv_viewer_sequence(const pv_viewer* v);      /* -1: none */
int pv_viewer_mode(const pv_viewer* v);          /* -1: none */
int pv_viewer_frame(const pv_viewer* v);
double pv_viewer_position(const pv_viewer* v);

/* The viewer keeps the surface and the slice alive; NULL removes them. */
void pv_viewer_set_surface(pv_viewer* v, const pv_surface* s, double paint_range);
void pv_viewer_set_paint_range(pv_viewer* v, double range);
void pv_viewer_set_slice(pv_viewer* v, const pv_slice* s, double level, bool contours, bool fill, double opacity);
char* pv_viewer_plane_name(const pv_viewer* v, int choice);
void pv_viewer_face_slice(pv_viewer* v);

/* Positions in points from the upper left corner; the insets are the parts of the view under panels. */
void pv_viewer_set_viewport(pv_viewer* v, double width, double height, double left, double top, double right, double bottom);
void pv_viewer_press(pv_viewer* v, double x, double y);
void pv_viewer_drag(pv_viewer* v, double x, double y, double now);
void pv_viewer_drag_move(pv_viewer* v, double x, double y);
void pv_viewer_drag_roll(pv_viewer* v, double x, double y);
void pv_viewer_release(pv_viewer* v, double now);
void pv_viewer_zoom(pv_viewer* v, double factor);
void pv_viewer_turn(pv_viewer* v, double right, double down);
void pv_viewer_reset_view(pv_viewer* v, bool animate);
void pv_viewer_look_along(pv_viewer* v, int axis, bool from_behind);
void pv_viewer_set_turning(pv_viewer* v, bool on);

int pv_viewer_atom_at(const pv_viewer* v, double x, double y);
/* Where an atom is on the screen; false: behind the camera, or there is no such atom. */
bool pv_viewer_project_atom(const pv_viewer* v, int atom, double* x, double* y);
void pv_viewer_click(pv_viewer* v, double x, double y);
void pv_viewer_hover(pv_viewer* v, double x, double y);
void pv_viewer_select(pv_viewer* v, const int* atoms, int count);
int pv_viewer_selection(const pv_viewer* v, int atoms[4]);
char* pv_viewer_measurement(const pv_viewer* v);
void pv_viewer_keep_measurement(pv_viewer* v);
void pv_viewer_clear_measurements(pv_viewer* v);
int pv_viewer_kept_measurements(const pv_viewer* v);

/* ---- drawing ------------------------------------------------------------------------------------------------------ */

/* Moves everything that moves to the time `now` (s); true while the picture goes on changing. */
bool pv_viewer_advance(pv_viewer* v, double now);

typedef struct pv_layer {
    const float* positions;       /* 3 per vertex */
    const float* normals;
    const uint8_t* colours;       /* 4 per vertex, or NULL */
    int vertex_count;
    const uint32_t* triangles;
    int triangle_count;
    uint64_t version;             /* changes with the data: upload again */
    pv_surface_uniforms look;
} pv_layer;

typedef struct pv_picture {
    const pv_sphere* spheres;
    int sphere_count;
    const pv_cylinder* cylinders;
    int cylinder_count;
    const pv_vertex* vertices;
    int vertex_count;
    const pv_sphere* halos;
    int halo_count;
    int layer_count;
    const uint8_t* slice;         /* RGBA, NULL without a slice */
    int slice_size;
    float slice_corners[4][3];    /* upper left, upper right, lower left, lower right */
    uint64_t geometry_version, slice_version, picture_version;
} pv_picture;

/* What is to be drawn; valid until the viewer changes. */
void pv_viewer_picture(pv_viewer* v, pv_picture* p);
void pv_viewer_layer(const pv_viewer* v, int k, pv_layer* l);
/* `picture`: number of the picture in a series that is averaged for smooth edges (0: the first). Depth from 0 to 1. */
void pv_viewer_uniforms(const pv_viewer* v, double pixels_wide, double pixels_high, int picture, bool transparent, pv_uniforms* u);
/* The overlay; returns the number of items, at most `capacity` are written. */
int pv_viewer_labels(const pv_viewer* v, pv_label* labels, int capacity);
int pv_viewer_lines(const pv_viewer* v, pv_line* lines, int capacity);

/* ---- pictures as files -------------------------------------------------------------------------------------------- */

/* Gives a viewer the view for a picture of another shape (width / height): everything in the free part of the view is in it. */
void pv_viewer_shape_picture(pv_viewer* v, double shape);

/* What a viewer shows, frozen for a picture of some shape: made on the thread of the viewer, used from any. */
typedef struct pv_scene pv_scene;
pv_scene* pv_scene_create(const pv_viewer* v, double shape, bool transparent, char** error);
void pv_scene_free(pv_scene* s);

enum { PV_PICTURE_PNG = 0, PV_PICTURE_PDF = 1, PV_PICTURE_SVG = 2 };
typedef struct pv_picture_options {
    int format;                   /* PV_PICTURE_* */
    bool ray;                     /* follow the light; without it a PDF or SVG is a drawing of areas and lines (a PNG needs it) */
    int width, height;            /* of a ray-traced picture, in pixels */
    double millimetres;           /* the width of a PDF or SVG */
    double dots_per_inch;         /* of a PNG */
} pv_picture_options;

typedef struct pv_file pv_file;
/* The content of the file. Can take a while. */
pv_file* pv_scene_export(const pv_scene* s, const pv_picture_options* options, pv_task* task, char** error);
const uint8_t* pv_file_bytes(const pv_file* f);
size_t pv_file_size(const pv_file* f);
void pv_file_free(pv_file* f);

#ifdef __cplusplus
}
#endif

#endif /* PSIVIEW_C_H */
