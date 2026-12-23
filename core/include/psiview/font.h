// The letters of labels in pictures that the core draws itself: a part of Inter SemiBold (assets/font/make_font.py).
#pragma once

#include <string>
#include <vector>

#include "psiview/drawing.h"

namespace psiview {

extern const char* const kFontCharacters;   // the character of glyph k + 1
extern const char* const kFontData;         // the font file, base64

class Font {
public:
    static const Font& labels();

    const std::string& file() const { return file_; }                       // TrueType
    int glyphs() const { return static_cast<int>(advances_.size()); }
    int glyph(unsigned character) const;                                    // 0: there is none, which looks like a box
    unsigned character(int glyph) const;                                    // of a glyph; 0: none
    double advance(int glyph) const { return advances_[static_cast<std::size_t>(glyph)]; }
    double ascent() const { return ascent_; }                               // for letters of size 1, as everything here
    double descent() const { return descent_; }
    double width(const std::string& text) const;
    // The outlines of a text that begins at `at`, on its base line; y runs down.
    void write(const std::string& text, const Point& at, double size, Path& path) const;

private:
    Font();
    std::string file_;
    std::vector<unsigned> characters_;
    std::vector<double> advances_;
    std::vector<Path> outlines_;
    double ascent_ = 0, descent_ = 0;
};

// The characters of a UTF-8 text
std::vector<unsigned> characters_of(const std::string& text);

}  // namespace psiview
