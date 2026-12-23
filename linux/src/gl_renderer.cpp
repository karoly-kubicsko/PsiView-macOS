#include "gl_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "shaders.h"

using namespace psiview;

namespace {

constexpr int kPeels = 6;      // layers of translucent surfaces
constexpr GLuint kScene = 0;   // binding of the uniform block

GLuint compile(GLenum kind, const std::vector<const char*>& parts, const std::string& name) {
    std::string source = "#version 330 core\n";
    for (const char* p : parts) source += p;
    const char* text = source.c_str();
    const GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &text, nullptr);
    glCompileShader(s);
    GLint good = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &good);
    if (!good) {
        char log[2000];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        throw std::runtime_error("shader " + name + ": " + log);
    }
    return s;
}

}  // namespace

GLRenderer::GLRenderer() {
    if (epoxy_gl_version() < 33) throw std::runtime_error("OpenGL 3.3 is needed, this computer offers " + std::to_string(epoxy_gl_version() / 10) + "." + std::to_string(epoxy_gl_version() % 10));
    const GLubyte* r = glGetString(GL_RENDERER);
    name_ = r ? reinterpret_cast<const char*>(r) : "";
    software_ = name_.find("llvmpipe") != std::string::npos || name_.find("softpipe") != std::string::npos || name_.find("SWR") != std::string::npos;

    using namespace shaders;
    const std::vector<std::pair<const char*, std::pair<std::vector<const char*>, std::vector<const char*>>>> list = {
        {"sphere", {{common, sphere_vertex}, {common, sphere_hit, sphere_fragment}}},
        {"bar", {{common, cylinder_vertex}, {common, cylinder_fragment}}},
        {"solid", {{common, solid_vertex}, {common, solid_fragment}}},
        {"surface", {{common, surface_vertex}, {common, surface_common, surface_opaque}}},
        {"glass surface", {{common, surface_vertex}, {common, surface_common, peel_common, surface_glass}}},
        {"halo", {{common, sphere_vertex}, {common, sphere_hit, peel_common, halo_fragment}}},
        {"slice", {{common, slice_vertex}, {common, peel_common, slice_fragment}}},
        {"occlusion", {{common, screen_vertex}, {common, occlusion_fragment}}},
        {"blur", {{common, screen_vertex}, {common, blur_fragment}}},
        {"shade", {{common, screen_vertex}, {common, shade_fragment}}},
        {"copy", {{common, screen_vertex}, {common, copy_fragment}}},
        {"present", {{common, screen_vertex}, {common, present_fragment}}},
        {"line", {{common, line_vertex}, {common, line_fragment}}},
        {"text", {{common, text_vertex}, {common, text_fragment}}},
        {"soften", {{common, screen_vertex}, {common, soften_fragment}}},
        {"spread", {{common, screen_vertex}, {common, spread_fragment}}},
        {"glass", {{common, glass_vertex}, {common, glass_fragment}}}};
    for (const auto& [name, parts] : list) {
        Program p;
        const GLuint v = compile(GL_VERTEX_SHADER, parts.first, name), f = compile(GL_FRAGMENT_SHADER, parts.second, name);
        p.id = glCreateProgram();
        glAttachShader(p.id, v);
        glAttachShader(p.id, f);
        glLinkProgram(p.id);
        glDeleteShader(v);
        glDeleteShader(f);
        GLint good = 0;
        glGetProgramiv(p.id, GL_LINK_STATUS, &good);
        if (!good) {
            char log[2000];
            glGetProgramInfoLog(p.id, sizeof log, nullptr, log);
            throw std::runtime_error(std::string("shader ") + name + ": " + log);
        }
        const GLuint block = glGetUniformBlockIndex(p.id, "Scene");
        if (block != GL_INVALID_INDEX) glUniformBlockBinding(p.id, block, kScene);
        programs_[name] = std::move(p);
    }
    glGenBuffers(1, &scene_);
    glBindBuffer(GL_UNIFORM_BUFFER, scene_);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(pv_uniforms), nullptr, GL_DYNAMIC_DRAW);
    glGenVertexArrays(1, &empty_);

    // instances and vertices, laid out as in psiview_types.h
    const auto array = [](GLuint& vao, GLuint& buffer, GLsizei stride, const std::vector<int>& sizes, GLuint divisor) {
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &buffer);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        std::size_t at = 0;
        for (GLuint k = 0; k < sizes.size(); ++k) {
            glEnableVertexAttribArray(k);
            glVertexAttribPointer(k, sizes[k], GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(at));
            glVertexAttribDivisor(k, divisor);
            at += static_cast<std::size_t>(sizes[k]) * sizeof(float);
        }
    };
    array(sphere_array_, sphere_buffer_, sizeof(pv_sphere), {4, 4, 4}, 1);
    array(halo_array_, halo_buffer_, sizeof(pv_sphere), {4, 4, 4}, 1);
    array(bar_array_, bar_buffer_, sizeof(pv_cylinder), {4, 4, 4, 4, 4}, 1);
    array(solid_array_, solid_buffer_, sizeof(pv_vertex), {4, 4, 4}, 0);
    array(line_array_, line_buffer_, sizeof(pv_line), {4, 4, 4}, 1);
    array(text_array_, text_buffer_, 5 * sizeof(float), {4, 1}, 0);
    glBindVertexArray(0);
    glGenTextures(1, &slice_);
    text_ = std::make_unique<TextAtlas>();
}

GLRenderer::~GLRenderer() {
    for (auto& [name, p] : programs_) glDeleteProgram(p.id);
    for (GLuint b : {scene_, sphere_buffer_, halo_buffer_, bar_buffer_, solid_buffer_, line_buffer_, text_buffer_}) glDeleteBuffers(1, &b);
    for (GLuint a : {empty_, sphere_array_, halo_array_, bar_array_, solid_array_, line_array_, text_array_}) glDeleteVertexArrays(1, &a);
    for (LayerBuffers& l : layers_) {
        for (GLuint b : {l.positions, l.normals, l.colours, l.triangles}) glDeleteBuffers(1, &b);
        glDeleteVertexArrays(1, &l.array);
    }
    glDeleteTextures(1, &slice_);
    release(fine_);
    release(coarse_);
    for (Target* t : {&screen_, &half_[0], &half_[1], &half_[2], &half_[3]}) release(*t);
}

GLRenderer::Program& GLRenderer::program(const char* name) {
    Program& p = programs_.at(name);
    glUseProgram(p.id);
    return p;
}

GLint GLRenderer::place(Program& p, const char* uniform) {
    const auto it = p.places.find(uniform);
    if (it != p.places.end()) return it->second;
    return p.places[uniform] = glGetUniformLocation(p.id, uniform);
}

void GLRenderer::use_texture(Program& p, const char* uniform, int unit, GLuint texture) {
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
    glBindTexture(GL_TEXTURE_2D, texture);
    glUniform1i(place(p, uniform), unit);
}

void GLRenderer::release(Target& t) {
    if (t.buffer) glDeleteFramebuffers(1, &t.buffer);
    if (!t.textures.empty()) glDeleteTextures(static_cast<GLsizei>(t.textures.size()), t.textures.data());
    if (t.depth) glDeleteTextures(1, &t.depth);
    t = {};
}

void GLRenderer::make(Target& t, int w, int h, const std::vector<GLenum>& formats, bool depth) {
    release(t);
    t.width = w;
    t.height = h;
    glGenFramebuffers(1, &t.buffer);
    glBindFramebuffer(GL_FRAMEBUFFER, t.buffer);
    const auto texture = [&](GLenum internal, GLenum format, GLenum type, GLenum attachment, GLint filter) {
        GLuint id;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internal), w, h, 0, format, type, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, GL_TEXTURE_2D, id, 0);
        return id;
    };
    std::vector<GLenum> outputs;
    for (std::size_t k = 0; k < formats.size(); ++k) {
        const GLenum f = formats[k], at = GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(k);
        t.textures.push_back(texture(f, f == GL_R8 ? GL_RED : GL_RGBA, f == GL_RGBA8 || f == GL_R8 ? GL_UNSIGNED_BYTE : GL_FLOAT, at, formats.size() > 1 ? GL_NEAREST : GL_LINEAR));
        outputs.push_back(at);
    }
    if (depth) t.depth = texture(GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, GL_DEPTH_ATTACHMENT, GL_NEAREST);
    glDrawBuffers(static_cast<GLsizei>(outputs.size()), outputs.data());
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) throw std::runtime_error("the graphics driver does not offer the pictures ΨView needs");
}

void GLRenderer::release(Buffers& b) {
    for (Target* t : {&b.parts, &b.open, &b.open2, &b.shaded, &b.peel[0], &b.peel[1], &b.clear, &b.series}) release(*t);
    b.width = b.height = 0;
}

void GLRenderer::resize(Buffers& b, int w, int h) {
    if (w == b.width && h == b.height) return;
    b.width = w;
    b.height = h;
    make(b.parts, w, h, {GL_RGBA8, GL_RGBA16F}, true);
    make(b.open, w, h, {GL_R8}, false);
    make(b.open2, w, h, {GL_R8}, false);
    make(b.shaded, w, h, {GL_RGBA16F}, false);
    make(b.peel[0], w, h, {GL_RGBA16F}, true);
    make(b.peel[1], w, h, {GL_RGBA16F}, true);
    make(b.clear, w, h, {GL_RGBA16F}, false);
    make(b.series, w, h, {GL_RGBA32F}, false);
    done_ = 0;
}

void GLRenderer::resize_screen(int w, int h) {
    if (w == width_ && h == height_) return;
    width_ = w;
    height_ = h;
    make(screen_, w, h, {GL_RGBA8}, false);
    for (int k = 0; k < 4; ++k) make(half_[k], std::max(1, w >> (k + 1)), std::max(1, h >> (k + 1)), {GL_RGBA8}, false);
}

void GLRenderer::set_scene(const pv_uniforms& u) {
    glBindBuffer(GL_UNIFORM_BUFFER, scene_);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof u, &u);
    glBindBufferBase(GL_UNIFORM_BUFFER, kScene, scene_);
}

// The mean of the pictures of a series
void GLRenderer::average(Buffers& b, int number) {
    glBindFramebuffer(GL_FRAMEBUFFER, b.series.buffer);
    glViewport(0, 0, b.width, b.height);
    glEnable(GL_BLEND);
    glBlendColor(0, 0, 0, 1.0f / static_cast<float>(number + 1));
    glBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
    use_texture(program("copy"), "picture", 0, b.shaded.textures[0]);
    screen();
    glDisable(GL_BLEND);
}

void GLRenderer::screen() {
    glBindVertexArray(empty_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void GLRenderer::load(Viewer& v) {
    v.update();
    if (v.geometry_version() != geometry_) {
        geometry_ = v.geometry_version();
        const auto fill = [](GLuint buffer, const auto& list) {
            glBindBuffer(GL_ARRAY_BUFFER, buffer);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(list.size() * sizeof(list[0])), list.data(), GL_DYNAMIC_DRAW);
            return static_cast<int>(list.size());
        };
        spheres_ = fill(sphere_buffer_, v.spheres());
        halos_ = fill(halo_buffer_, v.halos());
        bars_ = fill(bar_buffer_, v.cylinders());
        solids_ = fill(solid_buffer_, v.vertices());
    }
    while (layers_.size() < v.layers().size()) {
        LayerBuffers b;
        glGenVertexArrays(1, &b.array);
        for (GLuint* id : {&b.positions, &b.normals, &b.colours, &b.triangles}) glGenBuffers(1, id);
        layers_.push_back(b);
    }
    for (std::size_t k = 0; k < v.layers().size(); ++k) {
        const SurfaceLayer& l = v.layers()[k];
        LayerBuffers& b = layers_[k];
        if (b.version == l.version) continue;
        b.version = l.version;
        b.count = static_cast<int>(l.mesh->triangles.size());
        glBindVertexArray(b.array);
        const auto attribute = [](GLuint at, GLuint buffer, const std::vector<float>& data) {
            glBindBuffer(GL_ARRAY_BUFFER, buffer);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * sizeof(float)), data.data(), GL_STATIC_DRAW);
            glEnableVertexAttribArray(at);
            glVertexAttribPointer(at, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
        };
        attribute(0, b.positions, l.mesh->positions);
        attribute(1, b.normals, l.mesh->normals);
        if (l.colours.empty()) {
            glDisableVertexAttribArray(2);
        } else {
            glBindBuffer(GL_ARRAY_BUFFER, b.colours);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(l.colours.size()), l.colours.data(), GL_STATIC_DRAW);
            glEnableVertexAttribArray(2);
            glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, nullptr);
        }
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, b.triangles);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(l.mesh->triangles.size() * sizeof(std::uint32_t)), l.mesh->triangles.data(), GL_STATIC_DRAW);
    }
    if (v.slice_version() != slice_version_) {
        slice_version_ = v.slice_version();
        const Image& im = v.slice_image();
        if (im.width > 0) {
            glBindTexture(GL_TEXTURE_2D, slice_);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, im.width, im.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, im.rgba.data());
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }
}

void GLRenderer::draw_layer(const SurfaceLayer& l, LayerBuffers& b, Program& p) {
    glUniform4fv(place(p, "surface_colour"), 1, l.look.colour);
    glUniform4fv(place(p, "surface_style"), 1, l.look.style);
    glBindVertexArray(b.array);
    glDrawElements(GL_TRIANGLES, b.count, GL_UNSIGNED_INT, nullptr);
}

void GLRenderer::render(Viewer& v, Buffers& b, int picture, bool transparent) {
    const int w = b.width, h = b.height;
    const pv_uniforms u = v.uniforms(w, h, false, picture, transparent);
    set_scene(u);
    glViewport(0, 0, w, h);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DITHER);

    // ---- the opaque parts: colour, normal and depth of what is seen
    glBindFramebuffer(GL_FRAMEBUFFER, b.parts.buffer);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glClearColor(0, 0, 0, 0);
    glClearDepth(1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (spheres_) {
        program("sphere");
        glBindVertexArray(sphere_array_);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, spheres_);
    }
    if (bars_) {
        program("bar");
        glBindVertexArray(bar_array_);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 14, bars_);
    }
    if (solids_) {
        program("solid");
        glBindVertexArray(solid_array_);
        glDrawArrays(GL_TRIANGLES, 0, solids_);
    }
    const std::vector<SurfaceLayer>& layers = v.layers();
    bool glass = false;
    for (std::size_t k = 0; k < layers.size(); ++k) {
        if (static_cast<int>(layers[k].look.style[0]) == PV_SURFACE_GLASS) glass = true;
        else draw_layer(layers[k], layers_[k], program("surface"));
    }
    glDisable(GL_DEPTH_TEST);

    // ---- how open the surroundings are
    if (u.options[0] > 0) {
        Program& p = program("occlusion");
        glBindFramebuffer(GL_FRAMEBUFFER, b.open.buffer);
        use_texture(p, "depth_map", 0, b.parts.depth);
        use_texture(p, "normal_map", 1, b.parts.textures[1]);
        glUniform1i(place(p, "samples"), software_ ? 9 : 15);
        screen();
        for (int pass = 0; pass < 2; ++pass) {
            Program& q = program("blur");
            glBindFramebuffer(GL_FRAMEBUFFER, pass ? b.open.buffer : b.open2.buffer);
            use_texture(q, "open_map", 0, pass ? b.open2.textures[0] : b.open.textures[0]);
            use_texture(q, "depth_map", 1, b.parts.depth);
            glUniform2f(place(q, "direction"), pass ? 0.0f : 1.0f, pass ? 1.0f : 0.0f);
            screen();
        }
    }
    // ---- light and background
    {
        Program& p = program("shade");
        glBindFramebuffer(GL_FRAMEBUFFER, b.shaded.buffer);
        use_texture(p, "colour_map", 0, b.parts.textures[0]);
        use_texture(p, "normal_map", 1, b.parts.textures[1]);
        use_texture(p, "depth_map", 2, b.parts.depth);
        use_texture(p, "open_map", 3, b.open.textures[0]);
        screen();
    }
    // ---- the translucent parts, layer by layer from the front
    if (!glass && !halos_ && !v.slice_place()) return;
    glBindFramebuffer(GL_FRAMEBUFFER, b.clear.buffer);
    glClear(GL_COLOR_BUFFER_BIT);
    for (int layer = 0; layer < kPeels; ++layer) {
        Target &now = b.peel[layer % 2], &before = b.peel[1 - layer % 2];
        glBindFramebuffer(GL_FRAMEBUFFER, now.buffer);
        glEnable(GL_DEPTH_TEST);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const auto prepare = [&](Program& p) {
            use_texture(p, "opaque_depth", 0, b.parts.depth);
            use_texture(p, "last_depth", 1, before.depth);
            glUniform1i(place(p, "layer"), layer);
        };
        if (glass) {
            Program& p = program("glass surface");
            prepare(p);
            for (std::size_t k = 0; k < layers.size(); ++k)
                if (static_cast<int>(layers[k].look.style[0]) == PV_SURFACE_GLASS) draw_layer(layers[k], layers_[k], p);
        }
        if (halos_) {
            Program& p = program("halo");
            prepare(p);
            glBindVertexArray(halo_array_);
            glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, halos_);
        }
        if (v.slice_place()) {
            Program& p = program("slice");
            prepare(p);
            use_texture(p, "picture", 2, slice_);
            const SlicePlane& s = *v.slice_place();
            float corners[12];
            for (int k = 0; k < 4; ++k) {
                const Vec3 c = s.centre + (s.right * (k % 2 ? 1 : -1) + s.up * (k < 2 ? 1 : -1)) * s.half_width;
                for (int i = 0; i < 3; ++i) corners[3 * k + i] = static_cast<float>(c[i]);
            }
            glUniform3fv(place(p, "corners"), 4, corners);
            glBindVertexArray(empty_);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
        // under what has been gathered
        glDisable(GL_DEPTH_TEST);
        glBindFramebuffer(GL_FRAMEBUFFER, b.clear.buffer);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE_MINUS_DST_ALPHA, GL_ONE);
        use_texture(program("copy"), "picture", 0, now.textures[0]);
        screen();
        glDisable(GL_BLEND);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, b.shaded.buffer);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    use_texture(program("copy"), "picture", 0, b.clear.textures[0]);
    screen();
    glDisable(GL_BLEND);
}

void GLRenderer::overlay(Viewer& v, int w, int h) {
    glBindFramebuffer(GL_FRAMEBUFFER, screen_.buffer);
    glViewport(0, 0, w, h);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    const std::vector<pv_line> lines = v.lines();
    if (!lines.empty()) {
        program("line");
        glBindBuffer(GL_ARRAY_BUFFER, line_buffer_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(lines.size() * sizeof(pv_line)), lines.data(), GL_DYNAMIC_DRAW);
        glBindVertexArray(line_array_);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(lines.size()));
    }
    const std::vector<pv_label> labels = v.labels();
    if (!labels.empty()) {
        const double scale = w / std::max(v.viewport().width, 1.0);
        std::vector<float> data;
        for (int attempt = 0; attempt < 2; ++attempt) {
            data.clear();
            bool good = true;
            for (const pv_label& l : labels) {
                TextAtlas::Entry e;
                if (!text_->find(l, scale, e)) {
                    good = false;
                    break;
                }
                // on whole pixels, so that the letters stay sharp
                const float x0 = static_cast<float>(std::round(l.x * scale - 0.5 * e.width)), y0 = static_cast<float>(std::round(l.y * scale - 0.5 * e.height));
                const float x1 = x0 + static_cast<float>(e.width), y1 = y0 + static_cast<float>(e.height), s = 1.0f / TextAtlas::kSize;
                const float u0 = static_cast<float>(e.x) * s, v0 = static_cast<float>(e.y) * s, u1 = static_cast<float>(e.x + e.width) * s, v1 = static_cast<float>(e.y + e.height) * s;
                for (const auto& c : {std::array<float, 4>{x0, y0, u0, v0}, {x1, y0, u1, v0}, {x0, y1, u0, v1}, {x0, y1, u0, v1}, {x1, y0, u1, v0}, {x1, y1, u1, v1}}) {
                    data.insert(data.end(), c.begin(), c.end());
                    data.push_back(l.opacity);
                }
            }
            if (good) break;
        }
        use_texture(program("text"), "letters", 0, text_->texture());
        glBindBuffer(GL_ARRAY_BUFFER, text_buffer_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * sizeof(float)), data.data(), GL_DYNAMIC_DRAW);
        glBindVertexArray(text_array_);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(data.size() / 5));
    }
    glDisable(GL_BLEND);
}

void GLRenderer::glass(const std::vector<GlassPane>& panes, bool dark, bool contrast, int w, int h, double scale, GLuint target) {
    // the picture in four halvings, then back: a wide and even blur
    const int levels = scale > 1.5 ? 4 : 3;
    for (int k = 0; k < levels; ++k) {
        Program& p = program("soften");
        const Target& from = k ? half_[k - 1] : screen_;
        glBindFramebuffer(GL_FRAMEBUFFER, half_[k].buffer);
        glViewport(0, 0, half_[k].width, half_[k].height);
        use_texture(p, "picture", 0, from.textures[0]);
        glUniform2f(place(p, "texel"), 1.0f / static_cast<float>(from.width), 1.0f / static_cast<float>(from.height));
        screen();
    }
    for (int k = levels - 2; k >= 0; --k) {
        Program& p = program("spread");
        const Target& from = half_[k + 1];
        glBindFramebuffer(GL_FRAMEBUFFER, half_[k].buffer);
        glViewport(0, 0, half_[k].width, half_[k].height);
        use_texture(p, "picture", 0, from.textures[0]);
        glUniform2f(place(p, "texel"), 0.5f / static_cast<float>(from.width), 0.5f / static_cast<float>(from.height));
        screen();
    }
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, w, h);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    Program& p = program("glass");
    use_texture(p, "behind", 0, half_[0].textures[0]);
    // over a picture of the other brightness the glass is denser: what is written on it stays readable
    if (dark) glUniform4f(place(p, "tint"), 0.13f, 0.135f, 0.16f, contrast ? 0.86f : 0.62f);
    else glUniform4f(place(p, "tint"), 0.985f, 0.988f, 1.0f, contrast ? 0.86f : 0.60f);
    glUniform1f(place(p, "dark"), dark ? 1.0f : 0.0f);
    glBindVertexArray(empty_);
    for (const GlassPane& q : panes) {
        if (q.visible <= 0.01f || q.width < 2 || q.height < 2) continue;
        const float s = static_cast<float>(scale);
        glUniform4f(place(p, "pane"), q.x * s, q.y * s, q.width * s, q.height * s);
        glUniform1f(place(p, "corner"), std::min({q.corner, 0.5f * q.width, 0.5f * q.height}) * s);
        glUniform1f(place(p, "shade"), 26 * s);
        glUniform1f(place(p, "visible"), q.visible);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    glDisable(GL_BLEND);
}

bool GLRenderer::draw(Viewer& v, int w, int h, GLuint target, const std::vector<GlassPane>& panes, bool dark, bool moving) {
    if (w < 1 || h < 1) return false;
    resize_screen(w, h);
    load(v);
    const bool coarse = software_ && moving;
    if (v.picture_version() != picture_ || coarse != was_coarse_) {
        picture_ = v.picture_version();
        was_coarse_ = coarse;
        done_ = 0;
    }
    Buffers& b = coarse ? coarse_ : fine_;
    resize(b, coarse ? std::max(1, w / 2) : w, coarse ? std::max(1, h / 2) : h);
    const int series = coarse ? 1 : (software_ ? 6 : 32);
    if (done_ < series) {
        render(v, b, done_, false);
        average(b, done_);
        ++done_;
    }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    set_scene(v.uniforms(w, h, false, 0, false));
    Program& p = program("present");
    glBindFramebuffer(GL_FRAMEBUFFER, screen_.buffer);
    glViewport(0, 0, w, h);
    use_texture(p, "picture", 0, b.series.textures[0]);
    glUniform1i(place(p, "smooth_edges"), done_ < 3);
    screen();
    overlay(v, w, h);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, screen_.buffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    if (!panes.empty()) glass(panes, dark, dark != v.dark_background(), w, h, w / std::max(v.viewport().width, 1.0), target);
    glBindVertexArray(0);
    glUseProgram(0);
    glActiveTexture(GL_TEXTURE0);
    return done_ < series;
}

Image GLRenderer::picture(const Viewer& viewer, int w, int h, bool transparent, int series) {
    // the same camera; labels and lines keep the size they have on the screen relative to the molecule
    Viewer v = viewer;
    Viewport port = v.viewport();
    const double wide = port.free_width(), high = port.free_height(), ratio = static_cast<double>(w) / h;
    if (ratio * high >= wide) {
        port = {ratio * high, high, 0, 0, 0, 0};
    } else {   // a narrow picture gets more above and below: nothing at the sides is cut off
        const double more = 0.5 * (wide / ratio - high);
        port = {wide, wide / ratio, 0, more, 0, more};
    }
    v.set_viewport(port);
    const int old_w = width_, old_h = height_;
    Buffers b;
    resize(b, w, h);
    resize_screen(w, h);
    geometry_ = slice_version_ = 0;
    load(v);
    for (int k = 0; k < series; ++k) {
        render(v, b, k, transparent);
        average(b, k);
    }
    set_scene(v.uniforms(w, h, false, 0, transparent));
    Program& p = program("present");
    glBindFramebuffer(GL_FRAMEBUFFER, screen_.buffer);
    glViewport(0, 0, w, h);
    use_texture(p, "picture", 0, b.series.textures[0]);
    glUniform1i(place(p, "smooth_edges"), 0);
    screen();
    overlay(v, w, h);
    Image im;
    im.width = w;
    im.height = h;
    const std::size_t row = static_cast<std::size_t>(w) * 4;
    std::vector<std::uint8_t> flipped(row * static_cast<std::size_t>(h));
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, flipped.data());
    im.rgba.resize(flipped.size());
    for (std::size_t y = 0; y < static_cast<std::size_t>(h); ++y) std::memcpy(&im.rgba[y * row], &flipped[(static_cast<std::size_t>(h) - 1 - y) * row], row);
    for (std::size_t k = 0; k < im.rgba.size(); k += 4) {
        const unsigned a = im.rgba[k + 3];
        if (a == 0 || a == 255) continue;
        for (std::size_t c = 0; c < 3; ++c) im.rgba[k + c] = static_cast<std::uint8_t>(std::min(255u, (im.rgba[k + c] * 255u + a / 2) / a));
    }
    // the window starts afresh
    geometry_ = slice_version_ = 0;
    release(b);
    if (old_w > 0) resize_screen(old_w, old_h);
    done_ = 0;
    glBindVertexArray(0);
    glUseProgram(0);
    return im;
}
