#include "psiview/font.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace psiview {

namespace {

std::string from_base64(const char* s) {
    std::string out;
    unsigned bits = 0;
    int count = 0;
    for (; *s && *s != '='; ++s) {
        const char c = *s;
        const int v = c >= 'A' && c <= 'Z' ? c - 'A' : (c >= 'a' && c <= 'z' ? c - 'a' + 26 : (c >= '0' && c <= '9' ? c - '0' + 52 : (c == '+' ? 62 : 63)));
        bits = bits << 6 | static_cast<unsigned>(v);
        if ((count += 6) >= 8) out += static_cast<char>(bits >> (count -= 8) & 255);
    }
    return out;
}

// Big-endian numbers of a font file
class Reader {
public:
    Reader(const std::string& file, std::size_t at) : file_(file), at_(at) {}
    unsigned byte() { return at_ < file_.size() ? static_cast<unsigned char>(file_[at_++]) : 0; }
    unsigned word() {
        const unsigned high = byte();
        return high << 8 | byte();
    }
    int number() { return static_cast<std::int16_t>(word()); }
    std::size_t large() {
        const std::size_t high = word();
        return high << 16 | word();
    }
    void skip(std::size_t n) { at_ += n; }

private:
    const std::string& file_;
    std::size_t at_;
};

// One letter: quadratic curves between points on and off the outline
Path outline(Reader r, double em) {
    Path path;
    const int contours = r.number();
    if (contours <= 0) return path;
    r.skip(8);
    std::vector<std::size_t> ends;
    for (int k = 0; k < contours; ++k) ends.push_back(r.word());
    r.skip(r.word());   // instructions
    struct Knot {
        Point p;
        bool on = false;
    };
    const std::size_t n = ends.back() + 1;
    std::vector<unsigned> flags;
    while (flags.size() < n) {
        const unsigned f = r.byte();
        flags.push_back(f);
        if (f & 8)
            for (unsigned again = r.byte(); again > 0 && flags.size() < n; --again) flags.push_back(f);
    }
    std::vector<Knot> knots(n);
    for (const int axis : {0, 1}) {
        int v = 0;
        const unsigned is_short = axis ? 4 : 2, same = axis ? 32 : 16;
        for (std::size_t k = 0; k < n; ++k) {
            if (flags[k] & is_short) v += flags[k] & same ? static_cast<int>(r.byte()) : -static_cast<int>(r.byte());
            else if (!(flags[k] & same)) v += r.number();
            (axis ? knots[k].p.y : knots[k].p.x) = (axis ? -v : v) / em;
            knots[k].on = flags[k] & 1;
        }
    }
    std::size_t first = 0;
    for (const std::size_t last : ends) {
        const std::size_t count = last + 1 - first;
        const auto knot = [&](std::size_t k) -> const Knot& { return knots[first + k % count]; };
        // between two points off the outline there is one on it
        std::size_t start = 0;
        while (start < count && !knot(start).on) ++start;
        Point at = start < count ? knot(start).p : (knot(0).p + knot(1).p) * 0.5;
        if (start == count) start = 0;
        path.move(at);
        for (std::size_t k = 1; k <= count; ++k) {
            const Knot& q = knot(start + k);
            if (q.on) {
                if (k < count) path.line(q.p);
                at = q.p;
                continue;
            }
            const Knot& next = knot(start + k + 1);
            const Point end = next.on ? next.p : (q.p + next.p) * 0.5;
            path.curve(at + (q.p - at) * (2.0 / 3), end + (q.p - end) * (2.0 / 3), end);
            at = end;
            if (next.on) ++k;
        }
        path.close();
        first = last + 1;
    }
    return path;
}

}  // namespace

std::vector<unsigned> characters_of(const std::string& text) {
    std::vector<unsigned> out;
    for (std::size_t i = 0; i < text.size();) {
        const unsigned c = static_cast<unsigned char>(text[i]);
        const std::size_t n = c < 0x80 ? 1 : (c >= 0xF0 ? 4 : (c >= 0xE0 ? 3 : 2));
        unsigned u = n == 1 ? c : c & (0xFFu >> (n + 1));
        for (std::size_t k = 1; k < n && i + k < text.size(); ++k) u = u << 6 | (static_cast<unsigned char>(text[i + k]) & 0x3Fu);
        out.push_back(u);
        i += n;
    }
    return out;
}

const Font& Font::labels() {
    static const Font font;
    return font;
}

Font::Font() : file_(from_base64(kFontData)), characters_(characters_of(kFontCharacters)) {
    const auto table = [&](const char* name) {
        Reader r(file_, 4);
        const unsigned count = r.word();
        for (std::size_t k = 0; k < count; ++k)
            if (std::memcmp(&file_[12 + 16 * k], name, 4) == 0) return Reader(file_, 12 + 16 * k + 8).large();
        return file_.size();
    };
    const double em = Reader(file_, table("head") + 18).word();
    const bool wide = Reader(file_, table("head") + 50).word() != 0;
    Reader lines(file_, table("hhea") + 4);
    ascent_ = lines.number() / em;
    descent_ = -lines.number() / em;
    Reader metrics(file_, table("hmtx"));
    const std::size_t places = table("loca"), letters = table("glyf");
    const auto place = [&](std::size_t k) { return wide ? Reader(file_, places + 4 * k).large() : 2u * std::size_t{Reader(file_, places + 2 * k).word()}; };
    for (std::size_t k = 0; k <= characters_.size(); ++k) {
        advances_.push_back(metrics.word() / em);
        metrics.skip(2);
        outlines_.push_back(place(k + 1) > place(k) ? outline(Reader(file_, letters + place(k)), em) : Path{});
    }
}

int Font::glyph(unsigned character) const {
    const auto it = std::find(characters_.begin(), characters_.end(), character);
    return it == characters_.end() ? 0 : static_cast<int>(it - characters_.begin()) + 1;
}

unsigned Font::character(int glyph) const { return glyph > 0 && glyph < glyphs() ? characters_[static_cast<std::size_t>(glyph - 1)] : 0; }

double Font::width(const std::string& text) const {
    double w = 0;
    for (const unsigned c : characters_of(text)) w += advance(glyph(c));
    return w;
}

void Font::write(const std::string& text, const Point& at, double size, Path& path) const {
    double x = at.x;
    for (const unsigned c : characters_of(text)) {
        const std::size_t g = static_cast<std::size_t>(glyph(c));
        Path letter = outlines_[g];
        for (Point& p : letter.points) p = Point{x, at.y} + p * size;
        path.add(letter);
        x += advances_[g] * size;
    }
}

}  // namespace psiview
