// The labels as small pictures, drawn with Pango and kept in one texture.
#pragma once

#include <epoxy/gl.h>
#include <pango/pangocairo.h>

#include <map>
#include <string>

#include "psiview_types.h"

class TextAtlas {
public:
    struct Entry {
        int x = 0, y = 0, width = 0, height = 0;   // in the texture, in pixels
    };
    TextAtlas();
    ~TextAtlas();
    TextAtlas(const TextAtlas&) = delete;
    TextAtlas& operator=(const TextAtlas&) = delete;

    // The picture of a label at `scale` pixels per point. False when the texture was full and has been cleared: the caller
    // starts again.
    bool find(const pv_label& label, double scale, Entry& entry);
    GLuint texture() const { return texture_; }
    static constexpr int kSize = 2048;

private:
    void clear();
    GLuint texture_ = 0;
    PangoContext* context_ = nullptr;
    std::map<std::string, Entry> entries_;
    int x_ = 0, y_ = 0, row_ = 0;
};
