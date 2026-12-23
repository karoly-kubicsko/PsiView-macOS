#include "text_atlas.h"

#include <algorithm>
#include <cmath>
#include <vector>

TextAtlas::TextAtlas() {
    context_ = pango_font_map_create_context(pango_cairo_font_map_get_default());
    glGenTextures(1, &texture_);
    clear();
}

TextAtlas::~TextAtlas() {
    glDeleteTextures(1, &texture_);
    g_object_unref(context_);
}

void TextAtlas::clear() {
    entries_.clear();
    x_ = y_ = row_ = 0;
    const std::vector<unsigned char> nothing(static_cast<std::size_t>(kSize) * kSize * 4, 0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kSize, kSize, 0, GL_BGRA, GL_UNSIGNED_BYTE, nothing.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

bool TextAtlas::find(const pv_label& l, double scale, Entry& entry) {
    const double size = std::round(l.size * 2) / 2;   // half points: few different pictures while zooming
    char key[160];
    std::snprintf(key, sizeof key, "%s|%s|%d|%d|%.1f|%.2f|%02x%02x%02x", l.text, l.subscript, l.kind, l.dark, size, scale, static_cast<unsigned>(l.colour[0] * 255),
                  static_cast<unsigned>(l.colour[1] * 255), static_cast<unsigned>(l.colour[2] * 255));
    if (const auto it = entries_.find(key); it != entries_.end()) {
        entry = it->second;
        return true;
    }
    const auto layout_of = [&](const char* text, double points, PangoWeight weight) {
        PangoLayout* p = pango_layout_new(context_);
        PangoFontDescription* font = pango_font_description_from_string("Inter, Adwaita Sans, Cantarell, Sans");
        pango_font_description_set_absolute_size(font, points * scale * PANGO_SCALE);
        pango_font_description_set_weight(font, weight);
        pango_layout_set_font_description(p, font);
        pango_font_description_free(font);
        pango_layout_set_text(p, text, -1);
        return p;
    };
    const auto pixels = [](PangoLayout* p, int& w, int& h) { pango_layout_get_pixel_size(p, &w, &h); };
    PangoLayout* text = layout_of(l.text, size, PANGO_WEIGHT_SEMIBOLD);
    PangoLayout* sub = l.subscript[0] ? layout_of(l.subscript, 0.68 * size, PANGO_WEIGHT_MEDIUM) : nullptr;
    int tw, th, sw = 0, sh = 0;
    pixels(text, tw, th);
    if (sub) pixels(sub, sw, sh);
    const double rim = l.kind == PV_LABEL_ATOM ? 1.5 * scale : (l.kind == PV_LABEL_PLATE ? 0.8 * scale : 0);
    const double pad_x = (l.kind == PV_LABEL_ATOM ? 5 : (l.kind == PV_LABEL_PLATE ? 6.5 : 2)) * scale, pad_y = (l.kind == PV_LABEL_PLAIN ? 1 : 1.8) * scale;
    const double gap = sub ? 0.5 * scale : 0, content = tw + gap + sw;
    const int margin = 2, height = static_cast<int>(std::ceil(th + 2 * pad_y));
    int width = static_cast<int>(std::ceil(content + 2 * pad_x));
    if (l.kind == PV_LABEL_ATOM) width = std::max(width, height);   // a short one is a disc
    const int w = width + 2 * margin, h = height + 2 * margin;

    if (w > kSize || h > kSize) {
        entry = {};
        g_object_unref(text);
        if (sub) g_object_unref(sub);
        return true;
    }
    if (x_ + w > kSize) {
        x_ = 0;
        y_ += row_;
        row_ = 0;
    }
    if (y_ + h > kSize) {
        clear();
        g_object_unref(text);
        if (sub) g_object_unref(sub);
        return false;
    }
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t* cr = cairo_create(surface);
    const bool dark = l.dark != 0;
    if (l.kind != PV_LABEL_PLAIN) {
        const double r = l.kind == PV_LABEL_ATOM ? 0.5 * height - 0.5 * rim : 0.32 * height, x = margin + rim / 2, y = margin + rim / 2, bw = width - rim, bh = height - rim;
        cairo_new_sub_path(cr);
        cairo_arc(cr, x + bw - r, y + r, r, -G_PI / 2, 0);
        cairo_arc(cr, x + bw - r, y + bh - r, r, 0, G_PI / 2);
        cairo_arc(cr, x + r, y + bh - r, r, G_PI / 2, G_PI);
        cairo_arc(cr, x + r, y + r, r, G_PI, 1.5 * G_PI);
        cairo_close_path(cr);
        if (dark) cairo_set_source_rgba(cr, 0.10, 0.10, 0.12, 0.84);
        else cairo_set_source_rgba(cr, 1, 1, 1, 0.90);
        cairo_fill_preserve(cr);
        // the rim in the colour of the atom; white hydrogen has a grey one
        const double light = 0.299 * l.colour[0] + 0.587 * l.colour[1] + 0.114 * l.colour[2];
        if (l.kind == PV_LABEL_PLATE) cairo_set_source_rgba(cr, dark ? 1 : 0, dark ? 1 : 0, dark ? 1 : 0, 0.14);
        else if (light > 0.85) cairo_set_source_rgb(cr, dark ? 0.55 : 0.62, dark ? 0.55 : 0.62, dark ? 0.57 : 0.65);
        else cairo_set_source_rgb(cr, l.colour[0], l.colour[1], l.colour[2]);
        cairo_set_line_width(cr, rim);
        cairo_stroke(cr);
    }
    if (l.kind == PV_LABEL_PLAIN) cairo_set_source_rgb(cr, l.colour[0], l.colour[1], l.colour[2]);
    else cairo_set_source_rgb(cr, dark ? 0.96 : 0.09, dark ? 0.96 : 0.09, dark ? 0.97 : 0.11);
    const double left = margin + 0.5 * (width - content), top = margin + 0.5 * (height - th);
    cairo_move_to(cr, left, top);
    pango_cairo_show_layout(cr, text);
    if (sub) {
        cairo_set_source_rgba(cr, dark ? 0.85 : 0.2, dark ? 0.85 : 0.2, dark ? 0.88 : 0.24, 1);
        cairo_move_to(cr, left + tw + gap, top + 0.36 * th);
        pango_cairo_show_layout(cr, sub);
    }
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, cairo_image_surface_get_stride(surface) / 4);
    glTexSubImage2D(GL_TEXTURE_2D, 0, x_, y_, w, h, GL_BGRA, GL_UNSIGNED_BYTE, cairo_image_surface_get_data(surface));
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    cairo_surface_destroy(surface);
    g_object_unref(text);
    if (sub) g_object_unref(sub);
    entry = {x_, y_, w, h};
    entries_[key] = entry;
    x_ += w + 1;
    row_ = std::max(row_, h + 1);
    return true;
}
