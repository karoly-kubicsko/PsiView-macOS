#include <algorithm>
#include <cmath>

#include "psiview/text.h"
#include "psiview/writers.h"

namespace psiview {

namespace {

// A number of hundredths, as short as it can be written; with a blank before it where it would run into the one before.
void put(std::string& out, long hundredths, bool first = false) {
    if (hundredths < 0) out += '-';
    else if (!first) out += ' ';
    const long x = std::labs(hundredths), whole = x / 100, part = x % 100;
    if (whole > 0 || part == 0) out += std::to_string(whole);
    if (part == 0) return;
    out += '.';
    out += static_cast<char>('0' + part / 10);
    if (part % 10) out += static_cast<char>('0' + part % 10);
}
long hundredths(double x) { return std::lround(100 * x); }
std::string number(double x) {
    std::string s;
    put(s, hundredths(x), true);
    return s;
}

// Every place relative to the one before, as it was written: rounding does not add up.
std::string data_of(const Path& path) {
    std::string out;
    long x = 0, y = 0, start_x = 0, start_y = 0;
    char last = 0;
    std::size_t k = 0;
    for (const char step : path.steps) {
        if (step == 'Z') {
            out += 'z';
            x = start_x;
            y = start_y;
            last = 0;
            continue;
        }
        const char letter = step == 'M' ? 'm' : (step == 'L' ? 'l' : 'c');
        const bool again = letter == last && letter != 'm';
        if (!again) out += letter;
        const std::size_t n = step == 'C' ? 3 : 1;
        for (std::size_t i = 0; i < n; ++i) {
            const Point& p = path.points[k + i];
            put(out, hundredths(p.x) - x, !again && i == 0);
            put(out, hundredths(p.y) - y);
        }
        k += n;
        x = hundredths(path.points[k - 1].x);
        y = hundredths(path.points[k - 1].y);
        if (step == 'M') {
            start_x = x;
            start_y = y;
        }
        last = letter;
    }
    return out;
}

std::string hex(const Colour& c) {
    const auto byte = [](float x) { return static_cast<int>(std::max(0.0f, std::min(1.0f, x)) * 255 + 0.5f); };
    return format("#%02x%02x%02x", byte(c.r), byte(c.g), byte(c.b));
}

std::string escaped(const std::string& s) { return replace_all(replace_all(replace_all(replace_all(s, "&", "&amp;"), "<", "&lt;"), ">", "&gt;"), "\"", "&quot;"); }

std::string opacity(const char* name, double x) { return x > 0.9995 ? "" : std::string(" ") + name + "=\"" + format("%.3g", x) + "\""; }

void put(std::string& out, const std::vector<Shape>& shapes, const Drawing& d) {
    std::vector<const char*> ends;   // of the groups that are open
    for (const Shape& s : shapes) {
        switch (s.kind) {
            case Shape::Kind::area: out += "<path fill=\"" + hex(s.colour) + "\"" + opacity("fill-opacity", s.opacity) + " d=\"" + data_of(s.path) + "\"/>\n"; break;
            case Shape::Kind::line: {
                out += "<path fill=\"none\" stroke=\"" + hex(s.colour) + "\"" + opacity("stroke-opacity", s.opacity) + " stroke-width=\"" + number(s.width) + "\" stroke-linecap=\"" +
                       (s.dashes.empty() ? "round" : "butt") + "\" stroke-linejoin=\"round\"";
                std::string dashes;
                for (const double x : s.dashes) dashes += (dashes.empty() ? "" : " ") + number(x);
                if (!dashes.empty()) out += " stroke-dasharray=\"" + dashes + "\"";
                out += " d=\"" + data_of(s.path) + "\"/>\n";
                break;
            }
            case Shape::Kind::text:
                out += "<text x=\"" + number(s.at.x) + "\" y=\"" + number(s.at.y) + "\" font-size=\"" + number(s.size) + "\" fill=\"" + hex(s.colour) + "\"" + opacity("fill-opacity", s.opacity) + ">" + escaped(s.text);
                if (!s.below.empty())
                    out += "<tspan font-size=\"" + number(kBelowSize * s.size) + "\" dx=\"" + number(kBelowGap * s.size) + "\" dy=\"" + number(kBelowDrop * s.size) + "\" fill=\"" + hex(s.below_colour) + "\">" + escaped(s.below) + "</tspan>";
                out += "</text>\n";
                break;
            case Shape::Kind::gradient: out += "<rect id=\"background\" width=\"" + number(d.width) + "\" height=\"" + number(d.height) + "\" fill=\"" + (s.colours.size() > 1 ? "url(#shades)" : hex(s.colours[0])) + "\"/>\n"; break;
            case Shape::Kind::picture:
                out += "<image width=\"" + number(d.width) + "\" height=\"" + number(d.height) + "\" preserveAspectRatio=\"none\" xlink:href=\"data:image/png;base64," + base64(write_png(*s.image, 300)) + "\"/>\n";
                break;
            case Shape::Kind::group:
                out += "<g";
                if (!s.text.empty()) out += " id=\"" + escaped(s.text) + "\"";
                if (s.mask >= 0) out += " mask=\"url(#opacity" + std::to_string(s.mask) + ")\"";
                // letters that look alike on every system
                if (s.text == "labels") out += " font-family=\"Inter, 'SF Pro Text', 'Helvetica Neue', Helvetica, Arial, sans-serif\" font-weight=\"600\" text-anchor=\"middle\"";
                out += ">\n";
                // Safari, Quick Look and others with WebKit apply a mask to every path of a group, so that those that overlap add up.
                // A group in it that is a little translucent makes them paint its paths first and mask them as one.
                if (s.mask >= 0) out += "<g opacity=\"0.999\">\n";
                ends.push_back(s.mask >= 0 ? "</g>\n</g>\n" : "</g>\n");
                break;
            case Shape::Kind::end:
                out += ends.back();
                ends.pop_back();
                break;
        }
    }
}

}  // namespace

std::string write_svg(const Drawing& d, double width) {
    const std::string box = number(d.width) + "\" height=\"" + number(d.height);
    std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" version=\"1.1\" width=\"" + number(width) +
                      "mm\" height=\"" + number(width * d.height / d.width) + "mm\" viewBox=\"0 0 " + number(d.width) + " " + number(d.height) + "\">\n<title>" + escaped(d.title) + "</title>\n<desc>ΨView " PSIVIEW_VERSION "</desc>\n";
    std::string defs;
    for (const Shape& s : d.shapes) {
        if (s.kind != Shape::Kind::gradient || s.colours.size() < 2) continue;
        defs += "<linearGradient id=\"shades\" x1=\"0\" y1=\"0\" x2=\"0\" y2=\"1\">";
        for (std::size_t k = 0; k < s.colours.size(); ++k) defs += "<stop offset=\"" + format("%.4g", static_cast<double>(k) / static_cast<double>(s.colours.size() - 1)) + "\" stop-color=\"" + hex(s.colours[k]) + "\"/>";
        defs += "</linearGradient>\n";
    }
    for (std::size_t k = 0; k < d.masks.size(); ++k) {
        defs += "<mask id=\"opacity" + std::to_string(k) + "\" maskUnits=\"userSpaceOnUse\" x=\"0\" y=\"0\" width=\"" + box + "\">\n";
        put(defs, d.masks[k], d);
        defs += "</mask>\n";
    }
    if (!defs.empty()) out += "<defs>\n" + defs + "</defs>\n";
    put(out, d.shapes, d);
    return out + "</svg>\n";
}

}  // namespace psiview
