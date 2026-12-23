#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

#include "psiview/font.h"
#include "psiview/text.h"
#include "psiview/writers.h"

namespace psiview {

namespace {

// sRGB as an ICC profile (version 2, a matrix and a curve), so that the colours are those of the PNG files on every screen
std::string profile() {
    const auto big = [](std::uint32_t x, int bytes) {
        std::string s;
        for (int k = bytes - 1; k >= 0; --k) s += static_cast<char>(x >> (8 * k) & 255);
        return s;
    };
    const auto fixed = [&](double x) { return big(static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lround(65536 * x))), 4); };
    const auto xyz = [&](double x, double y, double z) { return "XYZ " + big(0, 4) + fixed(x) + fixed(y) + fixed(z); };
    const std::string name = "sRGB", copyright = "No copyright, use freely";
    std::string curve = "curv" + big(0, 4) + big(1024, 4);
    for (int k = 0; k < 1024; ++k) curve += big(static_cast<std::uint32_t>(std::lround(65535 * light_from_srgb(k / 1023.0))), 2);
    const std::vector<std::pair<std::string, std::string>> parts = {
        {"desc", "desc" + big(0, 4) + big(static_cast<std::uint32_t>(name.size() + 1), 4) + name + std::string(1 + 4 + 4 + 2 + 1 + 67, '\0')},
        {"cprt", "text" + big(0, 4) + copyright + '\0'},
        {"wtpt", xyz(0.9642, 1, 0.8249)},
        {"rXYZ", xyz(0.43607, 0.22249, 0.01392)},   // the primaries, adapted to D50
        {"gXYZ", xyz(0.38515, 0.71687, 0.09708)},
        {"bXYZ", xyz(0.14307, 0.06061, 0.71410)},
        {"rTRC", curve}, {"gTRC", ""}, {"bTRC", ""}};
    std::string table = big(static_cast<std::uint32_t>(parts.size()), 4), data;
    std::uint32_t at = 0, size = 0;
    for (const auto& [tag, content] : parts) {
        if (!content.empty()) {
            data += std::string((4 - data.size() % 4) % 4, '\0');
            at = static_cast<std::uint32_t>(128 + 4 + 12 * parts.size() + data.size());
            size = static_cast<std::uint32_t>(content.size());
            data += content;
        }
        table += tag + big(at, 4) + big(size, 4);   // the three channels share a curve
    }
    std::string head = big(static_cast<std::uint32_t>(128 + table.size() + data.size()), 4) + std::string(4, '\0') + big(0x02100000, 4) + "mntrRGB XYZ ";
    for (const std::uint32_t x : {2026u, 1u, 1u, 0u, 0u, 0u}) head += big(x, 2);
    head += "acsp";
    head += std::string(68 - head.size(), '\0') + fixed(0.9642) + fixed(1) + fixed(0.8249);
    head += std::string(128 - head.size(), '\0');
    return head + table + data;
}

void put(std::string& out, double x) { put_hundredths(out, std::lround(100 * x)); }
std::string number(double x) {
    std::string s;
    put(s, x);
    return s;
}
std::string share(double x) {
    std::string s = format("%.4f", clamp(x, 0, 1));
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s;
}

std::string text_string(const std::string& s) {   // UTF-16
    std::string out = "<FEFF";
    for (const unsigned c : characters_of(s)) out += c < 0x10000 ? format("%04X", c) : format("%04X%04X", 0xD800 + ((c - 0x10000) >> 10), 0xDC00 + ((c - 0x10000) & 0x3FF));
    return out + ">";
}

class File {
public:
    int reserve() {
        objects_.emplace_back();
        return static_cast<int>(objects_.size());
    }
    void put(int number, std::string content) { objects_[static_cast<std::size_t>(number - 1)] = std::move(content); }
    int add(std::string content) {
        const int n = reserve();
        put(n, std::move(content));
        return n;
    }
    int stream(const std::string& entries, const std::string& data) {
        const std::string packed = deflated(data);
        return add("<< " + entries + (entries.empty() ? "" : " ") + "/Filter /FlateDecode /Length " + std::to_string(packed.size()) + " >>\nstream\n" + packed + "\nendstream");
    }
    std::string finish(int root, int info) const {
        std::string out = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n", table = "0000000000 65535 f \n";
        for (std::size_t k = 0; k < objects_.size(); ++k) {
            table += format("%010zu 00000 n \n", out.size());
            out += std::to_string(k + 1) + " 0 obj\n" + objects_[k] + "\nendobj\n";
        }
        const std::string count = std::to_string(objects_.size() + 1);
        const std::size_t at = out.size();
        return out + "xref\n0 " + count + "\n" + table + "trailer\n<< /Size " + count + " /Root " + std::to_string(root) + " 0 R /Info " + std::to_string(info) + " 0 R >>\nstartxref\n" + std::to_string(at) + "\n%%EOF\n";
    }

private:
    std::vector<std::string> objects_;
};

std::string reference(int n) { return std::to_string(n) + " 0 R"; }

// What a page or a mask needs besides its content
struct Resources {
    std::map<std::string, int> opacities;     // by their share as text
    std::map<std::string, std::string> states, pictures;
    std::set<int> glyphs;
    std::string shading;
};

class Content {
public:
    Content(const Drawing& d, Resources& r, bool grey) : drawing_(d), resources_(r), grey_(grey) {}

    std::string out;
    std::vector<std::string> groups;          // the content of those with a mask

    // From shape `k` to the end of the group it is in; the number of the shape after it
    std::size_t put(const std::vector<Shape>& shapes, std::size_t k = 0) {
        for (; k < shapes.size(); ++k) {
            const Shape& s = shapes[k];
            switch (s.kind) {
                case Shape::Kind::area:
                    begin(s.opacity);
                    colour(s.colour, false);
                    path(s.path);
                    out += "f\n";
                    end(s.opacity);
                    break;
                case Shape::Kind::line:
                    begin(s.opacity);
                    colour(s.colour, true);
                    out += number(s.width) + " w " + (s.dashes.empty() ? "1 J 1 j " : "0 J 1 j [");
                    for (const double x : s.dashes) out += number(x) + " ";
                    if (!s.dashes.empty()) out += "] 0 d ";
                    path(s.path);
                    out += s.dashes.empty() ? "S\n" : "S [] 0 d\n";
                    end(s.opacity);
                    break;
                case Shape::Kind::text: {
                    const Font& font = Font::labels();
                    const double first = font.width(s.text) * s.size, second = s.below.empty() ? 0 : (kBelowGap + font.width(s.below) * kBelowSize) * s.size;
                    const double x = s.at.x - 0.5 * (first + second);
                    begin(s.opacity);
                    letters(s.text, {x, s.at.y}, s.size, s.colour);
                    if (!s.below.empty()) letters(s.below, {x + first + kBelowGap * s.size, s.at.y + kBelowDrop * s.size}, kBelowSize * s.size, s.below_colour);
                    end(s.opacity);
                    break;
                }
                case Shape::Kind::gradient:
                    if (s.colours.size() > 1) {
                        out += "/Shades sh\n";
                    } else {
                        colour(s.colours[0], false);
                        out += "0 0 " + number(drawing_.width) + " " + number(drawing_.height) + " re f\n";
                    }
                    break;
                case Shape::Kind::picture: out += "q " + number(drawing_.width) + " 0 0 " + number(-drawing_.height) + " 0 " + number(drawing_.height) + " cm /Picture Do Q\n"; break;
                case Shape::Kind::group: {
                    if (!s.text.empty()) out += "% " + s.text + "\n";
                    if (s.mask < 0) {
                        k = put(shapes, k + 1);
                        break;
                    }
                    // A mask works on every single thing that is painted: only as a whole do areas that overlap not add up.
                    std::string before;
                    std::swap(out, before);
                    colour_.clear();
                    k = put(shapes, k + 1);
                    groups.push_back(std::move(out));
                    out = before + "q /Mask" + std::to_string(s.mask) + " gs /Group" + std::to_string(groups.size() - 1) + " Do Q\n";
                    colour_.clear();
                    break;
                }
                case Shape::Kind::end: return k;
            }
        }
        return k;
    }

private:
    void begin(double opacity) {
        if (opacity > 0.9995) return;
        const std::string x = share(opacity);
        const auto it = resources_.opacities.emplace(x, static_cast<int>(resources_.opacities.size())).first;
        out += "q /Clear" + std::to_string(it->second) + " gs\n";
        colour_.clear();
    }
    void end(double opacity) {
        if (opacity > 0.9995) return;
        out += "Q\n";
        colour_.clear();
    }
    void colour(const Colour& c, bool line) {
        const std::string s = grey_ ? share(static_cast<double>(c.g)) + (line ? " G " : " g ")
                                    : share(static_cast<double>(c.r)) + " " + share(static_cast<double>(c.g)) + " " + share(static_cast<double>(c.b)) + (line ? " RG " : " rg ");
        if (s == colour_) return;
        out += s;
        colour_ = s;
    }
    void path(const Path& p) {
        std::size_t k = 0;
        for (const char step : p.steps) {
            const std::size_t n = step == 'C' ? 3 : (step == 'Z' ? 0 : 1);
            for (std::size_t i = 0; i < n; ++i)
                for (const double x : {p.points[k + i].x, p.points[k + i].y}) {
                    psiview::put(out, x);
                    out += ' ';
                }
            k += n;
            out += step == 'M' ? "m\n" : (step == 'L' ? "l\n" : (step == 'C' ? "c\n" : "h\n"));
        }
    }
    void letters(const std::string& text, const Point& at, double size, const Colour& c) {
        const Font& font = Font::labels();
        colour(c, false);
        out += "BT /Letters " + number(size) + " Tf 1 0 0 -1 " + number(at.x) + " " + number(at.y) + " Tm <";
        for (const unsigned u : characters_of(text)) {
            const int g = font.glyph(u);
            resources_.glyphs.insert(g);
            out += format("%04X", static_cast<unsigned>(g));
        }
        out += "> Tj ET\n";
    }

    const Drawing& drawing_;
    Resources& resources_;
    const bool grey_;
    std::string colour_;
};

int add_font(File& file, const std::set<int>& glyphs) {
    const Font& font = Font::labels();
    const std::string name = "/PSIVEW+Inter-SemiBold";   // six letters before the plus: a part of a font
    const int data = file.stream("/Length1 " + std::to_string(font.file().size()), font.file());
    const int descriptor = file.add("<< /Type /FontDescriptor /FontName " + name + " /Flags 4 /FontBBox [-200 -300 1100 1000] /ItalicAngle 0 /Ascent " + number(1000 * font.ascent()) + " /Descent " +
                                    number(-1000 * font.descent()) + " /CapHeight 727 /StemV 120 /FontFile2 " + reference(data) + " >>");
    std::string widths;
    for (int g = 0; g < font.glyphs(); ++g) widths += (g ? " " : "") + number(1000 * font.advance(g));
    const int letters = file.add("<< /Type /Font /Subtype /CIDFontType2 /BaseFont " + name + " /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /FontDescriptor " + reference(descriptor) +
                                 " /DW 1000 /W [0 [" + widths + "]] /CIDToGIDMap /Identity >>");
    std::string codes;
    int count = 0;
    for (const int g : glyphs)
        if (const unsigned c = font.character(g)) {
            codes += format("<%04X> <%04X>\n", static_cast<unsigned>(g), c);
            ++count;
        }
    const int unicode = file.stream("", "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n/CMapName /Adobe-Identity-UCS def\n"
                                        "/CMapType 2 def\n1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n" + std::to_string(std::min(count, 100)) + " beginbfchar\n" + codes +
                                        "endbfchar\nendcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n");
    return file.add("<< /Type /Font /Subtype /Type0 /BaseFont " + name + " /Encoding /Identity-H /DescendantFonts [" + reference(letters) + "] /ToUnicode " + reference(unicode) + " >>");
}

int add_picture(File& file, const Image& im) {
    std::string colours, opacity;
    bool opaque = true;
    for (std::size_t k = 0; k < im.rgba.size(); k += 4) {
        for (std::size_t c = 0; c < 3; ++c) colours += static_cast<char>(im.rgba[k + c]);
        opacity += static_cast<char>(im.rgba[k + 3]);
        opaque = opaque && im.rgba[k + 3] == 255;
    }
    const std::string size = "/Type /XObject /Subtype /Image /Width " + std::to_string(im.width) + " /Height " + std::to_string(im.height) + " /BitsPerComponent 8 /Interpolate true";
    const std::string mask = opaque ? "" : " /SMask " + reference(file.stream(size + " /ColorSpace /DeviceGray", opacity));
    return file.stream(size + " /ColorSpace /DeviceRGB" + mask, colours);
}

std::string dictionary(const Resources& r, const std::string& more) {
    std::string states;
    for (const auto& [x, k] : r.opacities) states += "/Clear" + std::to_string(k) + " << /Type /ExtGState /ca " + x + " /CA " + x + " >> ";
    for (const auto& [name, content] : r.states) states += "/" + name + " " + content + " ";
    return "<< /ProcSet [/PDF /Text /ImageC /ImageB]" + (states.empty() ? "" : " /ExtGState << " + states + ">>") + more + " >>";
}

// The drawing in the units of the page
Drawing enlarged(Drawing d, double scale) {
    const auto enlarge = [&](std::vector<Shape>& shapes) {
        for (Shape& s : shapes) {
            for (Point& p : s.path.points) p = p * scale;
            for (double& x : s.dashes) x *= scale;
            s.at = s.at * scale;
            s.width *= scale;
            s.size *= scale;
        }
    };
    enlarge(d.shapes);
    for (std::vector<Shape>& m : d.masks) enlarge(m);
    d.width *= scale;
    d.height *= scale;
    return d;
}

}  // namespace

std::string write_pdf(const Drawing& drawing, double width) {
    // Not by a matrix: Preview and everything else with Quartz cuts a soft mask off at the size of the page before it is scaled.
    const Drawing d = enlarged(drawing, width / 25.4 * 72 / drawing.width);
    File file;
    const int catalogue = file.reserve(), pages = file.reserve(), page = file.reserve();
    Resources needs;
    // ---- the masks: groups in grey, whose brightness is the opacity
    for (std::size_t k = 0; k < d.masks.size(); ++k) {
        Resources inner;
        Content c(d, inner, true);
        c.put(d.masks[k]);
        const int form = file.stream("/Type /XObject /Subtype /Form /BBox [0 0 " + number(d.width) + " " + number(d.height) + "] /Group << /S /Transparency /CS /DeviceGray /I true >> /Resources " + dictionary(inner, ""), c.out);
        needs.states["Mask" + std::to_string(k)] = "<< /Type /ExtGState /SMask << /Type /Mask /S /Luminosity /G " + reference(form) + " >> >>";
    }
    Content c(d, needs, false);
    c.put(d.shapes);
    const std::string colours = " /ColorSpace << /DefaultRGB [/ICCBased " + reference(file.stream("/N 3 /Alternate /DeviceRGB", profile())) + "] >>";
    std::string more = colours, objects;
    for (std::size_t k = 0; k < c.groups.size(); ++k)
        objects += "/Group" + std::to_string(k) + " " + reference(file.stream("/Type /XObject /Subtype /Form /BBox [0 0 " + number(d.width) + " " + number(d.height) + "] /Group << /S /Transparency /CS /DeviceRGB /I true >> /Resources " + dictionary({}, colours), c.groups[k])) + " ";
    for (const Shape& s : d.shapes) {
        if (s.kind == Shape::Kind::picture) objects += "/Picture " + reference(add_picture(file, *s.image)) + " ";
        if (s.kind != Shape::Kind::gradient || s.colours.size() < 2) continue;
        std::string samples;
        for (const Colour& q : s.colours)
            for (const float x : {q.r, q.g, q.b}) samples += static_cast<char>(static_cast<int>(clamp(static_cast<double>(x), 0, 1) * 255 + 0.5));
        const int shades = file.stream("/FunctionType 0 /Domain [0 1] /Range [0 1 0 1 0 1] /Size [" + std::to_string(s.colours.size()) + "] /BitsPerSample 8", samples);
        more += " /Shading << /Shades << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 0 " + number(d.height) + "] /Function " + reference(shades) + " /Extend [true true] >> >>";
    }
    if (!objects.empty()) more += " /XObject << " + objects + ">>";
    if (!needs.glyphs.empty()) more += " /Font << /Letters " + reference(add_font(file, needs.glyphs)) + " >>";
    // y runs down in a drawing and up on a page
    const int content = file.stream("", "1 0 0 -1 0 " + number(d.height) + " cm\n" + c.out);
    file.put(catalogue, "<< /Type /Catalog /Pages " + reference(pages) + " >>");
    file.put(pages, "<< /Type /Pages /Kids [" + reference(page) + "] /Count 1 >>");
    // (No transparency group for the page as a whole: TeX warns where there are several such figures on one.)
    file.put(page, "<< /Type /Page /Parent " + reference(pages) + " /MediaBox [0 0 " + number(d.width) + " " + number(d.height) + "] /Contents " + reference(content) + " /Resources " + dictionary(needs, more) + " >>");
    const int info = file.add("<< /Title " + text_string(d.title) + " /Creator " + text_string("ΨView " PSIVIEW_VERSION) + " /Producer " + text_string("ΨView " PSIVIEW_VERSION) + " >>");
    return file.finish(catalogue, info);
}

}  // namespace psiview
