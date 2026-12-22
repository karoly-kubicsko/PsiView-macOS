/*
 * The plain data the core hands to the renderers (OpenGL on Linux, Metal on macOS). The structures are read by the
 * graphics card as they are: every member sits where std140 and Metal expect it.
 */
#ifndef PSIVIEW_TYPES_H
#define PSIVIEW_TYPES_H

#include <stdint.h>

/* A sphere, drawn as an exact (ray-traced) one. */
typedef struct pv_sphere {
    float centre[3];
    float radius;
    float colour[4];        /* sRGB, alpha: 1, or less for a translucent sphere */
    float tag;              /* tells the parts apart for the outlines */
    float glow;             /* 0: lit; 1: its own colour, without light */
    float reserved[2];
} pv_sphere;

/* A round bar from a to b, half in the colour of each end. */
typedef struct pv_cylinder {
    float a[3];
    float radius;
    float b[3];
    float tag;
    float colour_a[4];
    float colour_b[4];
    float glow;
    float reserved[3];
} pv_cylinder;

/* Three make a triangle (arrow heads). */
typedef struct pv_vertex {
    float position[3];
    float tag;
    float normal[3];
    float glow;
    float colour[4];
} pv_vertex;

/* A line of the overlay, in points from the upper left corner. */
typedef struct pv_line {
    float x0, y0, x1, y1;
    float width;
    float reserved[3];
    float colour[4];
} pv_line;

enum { PV_LABEL_ATOM = 0, PV_LABEL_PLATE = 1, PV_LABEL_PLAIN = 2 };

/* A text of the overlay, centred at (x, y) in points. */
typedef struct pv_label {
    char text[40];          /* UTF-8 */
    char subscript[8];      /* of an atom: its number */
    float x, y;
    float opacity;
    float size;             /* of the letters, in points */
    float colour[4];        /* of the rim (atoms) or of the letters (plain) */
    int32_t kind;
    int32_t dark;           /* light letters on a dark plate */
} pv_label;

/* Everything the shaders need besides the geometry. */
typedef struct pv_uniforms {
    float view[16];
    float projection[16];
    float inverse_projection[16];
    float background_top[4];     /* linear RGB; alpha 0 for a transparent picture */
    float background_bottom[4];
    float key_light[4];          /* direction towards the light in camera axes, intensity */
    float fill_light[4];
    float rim_light[4];
    float ambient[4];            /* light from above, from below, gloss, sharpness of the highlight */
    float fog[4];                /* start and end (bohr from the camera), amount, 1 for perspective */
    float viewport[4];           /* width and height in pixels, and their inverses */
    float options[4];            /* occlusion, outlines, pixels per point, number of the picture (for the noise) */
    float occlusion[4];          /* radius (bohr), bias (bohr), spare, spare */
} pv_uniforms;

enum { PV_SURFACE_GLASS = 0, PV_SURFACE_SOLID = 1, PV_SURFACE_MESH = 2 };

/* How a surface is drawn. */
typedef struct pv_surface_uniforms {
    float colour[4];             /* sRGB and opacity */
    float style[4];              /* PV_SURFACE_*, spacing of the mesh lines (bohr), 1: colours per vertex, spare */
} pv_surface_uniforms;

#endif /* PSIVIEW_TYPES_H */
