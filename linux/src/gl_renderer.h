// Draws a Viewer with OpenGL 3.3, into the window or into a picture.
#pragma once

#include <epoxy/gl.h>

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "psiview/viewer.h"
#include "text_atlas.h"

// A pane of glass over the picture, in points from the upper left corner of the view.
struct GlassPane {
    float x = 0, y = 0, width = 0, height = 0;
    float corner = 18;
    float visible = 1;
};

class GLRenderer {
public:
    GLRenderer();     // needs a current context
    ~GLRenderer();
    GLRenderer(const GLRenderer&) = delete;
    GLRenderer& operator=(const GLRenderer&) = delete;

    // One picture into `target`. While nothing changes the pictures of a series are averaged: smooth edges, smooth shadows.
    // True while another picture would still improve it. `moving`: without a graphics card a picture that changes at once is
    // drawn with half the resolution.
    bool draw(psiview::Viewer& viewer, int width, int height, GLuint target, const std::vector<GlassPane>& panes, bool dark_panes, bool moving);

    // A finished picture of any size, from the upper left corner, not premultiplied. The camera is that of the viewer;
    // everything in the free part of its view is in the picture, whatever its shape.
    psiview::Image picture(const psiview::Viewer& viewer, int width, int height, bool transparent, int series = 24);

    // Drawn by the processor instead of a graphics card
    bool software() const { return software_; }
    const std::string& name() const { return name_; }

private:
    struct Program {
        GLuint id = 0;
        std::map<std::string, GLint> places;
    };
    struct Target {
        GLuint buffer = 0;
        std::vector<GLuint> textures;
        GLuint depth = 0;
        int width = 0, height = 0;
    };
    struct LayerBuffers {
        GLuint array = 0, positions = 0, normals = 0, colours = 0, triangles = 0;
        int count = 0;
        std::uint64_t version = 0;
    };

    Program& program(const char* name);
    GLint place(Program& p, const char* uniform);
    void use_texture(Program& p, const char* uniform, int unit, GLuint texture);
    void make(Target& t, int w, int h, const std::vector<GLenum>& formats, bool depth);
    void release(Target& t);
    // The pictures a view of some size is made of
    struct Buffers {
        Target parts, open, open2, shaded, peel[2], clear, series;
        int width = 0, height = 0;
    };
    void resize(Buffers& b, int w, int h);
    void resize_screen(int w, int h);
    void release(Buffers& b);
    void average(Buffers& b, int number);
    void screen();
    void load(psiview::Viewer& viewer);
    void render(psiview::Viewer& viewer, Buffers& b, int picture, bool transparent);
    void set_scene(const pv_uniforms& u);
    void draw_layer(const psiview::SurfaceLayer& layer, LayerBuffers& b, Program& p);
    void overlay(psiview::Viewer& viewer, int w, int h);
    void glass(const std::vector<GlassPane>& panes, bool dark, bool contrast, int w, int h, double scale, GLuint target);

    std::map<std::string, Program> programs_;
    GLuint scene_ = 0, empty_ = 0;
    GLuint sphere_array_ = 0, sphere_buffer_ = 0, halo_array_ = 0, halo_buffer_ = 0, bar_array_ = 0, bar_buffer_ = 0, solid_array_ = 0, solid_buffer_ = 0;
    GLuint line_array_ = 0, line_buffer_ = 0, text_array_ = 0, text_buffer_ = 0;
    GLuint slice_ = 0;
    int spheres_ = 0, halos_ = 0, bars_ = 0, solids_ = 0;
    std::vector<LayerBuffers> layers_;
    std::uint64_t geometry_ = 0, slice_version_ = 0, picture_ = 0;

    Buffers fine_, coarse_;
    Target screen_, half_[4];
    int width_ = 0, height_ = 0, done_ = 0;
    bool was_coarse_ = false;
    std::unique_ptr<TextAtlas> text_;
    std::string name_;
    bool software_ = false;
};
