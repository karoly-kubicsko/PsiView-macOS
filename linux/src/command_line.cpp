#include "command_line.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>

#include "gl_renderer.h"
#include "off_screen.h"
#include "psiview/export.h"
#include "psiview/readers.h"
#include "psiview/text.h"
#include "psiview/writers.h"

using namespace psiview;

const char* const kUsage =
    "ΨView – molecules and orbitals in 3D\n"
    "\n"
    "  psiview [FILE ...]                     open files in windows\n"
    "  psiview FILE --picture OUT ...         draw a picture without a window: a .png, .pdf or .svg file\n"
    "\n"
    "What is shown:\n"
    "  --show NAME          an orbital (HOMO, LUMO, HOMO-1, LUMO+2, or its number), density, spin, potential, none\n"
    "  --set NAME           the orbitals to choose from: alpha, beta, natural, or their number\n"
    "  --isovalue X         of the surface (default: chosen for the orbital)\n"
    "  --slice N            a slice: 1 the plane of the two longest axes, 2 or 3 the others\n"
    "  --mode N             normal mode N with its arrows\n"
    "  --frame N            geometry N of an optimisation, a scan or a trajectory\n"
    "How it is drawn:\n"
    "  --atoms STYLE        balls, sticks, spheres, lines, none\n"
    "  --surface STYLE      glass, solid, mesh\n"
    "  --opacity X          of glass, 0 to 1\n"
    "  --colours N          pair of colours, 1 to 5\n"
    "  --labels WHAT        elements, numbers, charges\n"
    "  --background NAME    light, dark, white, black, studio\n"
    "  --bond-lengths  --outlines  --axes  --parallel (no perspective)  --no-shadows  --no-depth-cue\n"
    "The view:\n"
    "  --view AXIS          along x, y, z, -x, -y or -z\n"
    "  --turn DEG  --tilt DEG  --zoom X\n"
    "The picture:\n"
    "  --size WxH           in pixels (default 1600x1200); of PDF and SVG the shape\n"
    "  --width CM           of PDF and SVG on paper, in centimetres (default 17.4)\n"
    "  --transparent        without a background\n"
    "  --ray                follow the light: slow, with real shadows; in PDF and SVG instead of a drawing\n"
    "\n"
    "  --help  --version\n";

Options read_command_line(int argc, char** argv) {
    Options o;
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const auto eq = a.find('=');
        if (a.rfind("--", 0) == 0 && eq != std::string::npos) {
            args.push_back(a.substr(0, eq));
            args.push_back(a.substr(eq + 1));
        } else {
            args.push_back(a);
        }
    }
    const auto choose = [&](const std::string& option, const std::string& value, const std::vector<std::string>& names) {
        const auto it = std::find(names.begin(), names.end(), lower(value));
        if (it != names.end()) return static_cast<int>(it - names.begin());
        std::string list;
        for (const std::string& n : names) list += (list.empty() ? "" : ", ") + n;
        throw std::invalid_argument(option + ": “" + value + "” is none of " + list);
    };
    try {
        for (std::size_t i = 0; i < args.size(); ++i) {
            const std::string& a = args[i];
            const auto value = [&]() -> const std::string& {
                if (i + 1 >= args.size()) throw std::invalid_argument(a + " needs a value");
                return args[++i];
            };
            const auto number = [&](double lo, double hi) {
                double x;
                const std::string& v = value();
                if (!to_number(v, x) || x < lo || x > hi) throw std::invalid_argument(a + ": “" + v + "” is not a number from " + format("%g", lo) + " to " + format("%g", hi));
                return x;
            };
            const auto set = [&](auto member, auto x) {
                o.style.*member = x;
                o.style_changes.push_back([=](Style& s) { s.*member = x; });
            };
            if (a == "--help" || a == "-h") o.help = true;
            else if (a == "--version") o.version = true;
            else if (a == "--picture") o.picture = value();
            else if (a == "--size") {
                const std::string v = value();
                if (std::sscanf(v.c_str(), "%dx%d", &o.width, &o.height) != 2 || o.width < 16 || o.height < 16 || o.width > 16384 || o.height > 16384)
                    throw std::invalid_argument("--size: “" + v + "” is not a size such as 1600x1200");
            } else if (a == "--transparent") o.transparent = true;
            else if (a == "--ray") o.ray = true;
            else if (a == "--width") o.centimetres = number(1, 500);
            else if (a == "--show") o.show = value();
            else if (a == "--set") o.set = value();
            else if (a == "--isovalue") o.isovalue = number(1e-9, 1e6);
            else if (a == "--slice") o.slice = static_cast<int>(number(1, 3));
            else if (a == "--mode") o.mode = static_cast<int>(number(1, 1e6));
            else if (a == "--frame") o.frame = static_cast<int>(number(1, 1e7));
            else if (a == "--view") o.view = std::vector<std::string>{"x", "y", "z", "-x", "-y", "-z"}[static_cast<std::size_t>(choose(a, value(), {"x", "y", "z", "-x", "-y", "-z"}))];
            else if (a == "--turn") o.turn = number(-3600, 3600);
            else if (a == "--tilt") o.tilt = number(-3600, 3600);
            else if (a == "--zoom") o.zoom = number(0.01, 100);
            else if (a.rfind("--", 0) == 0) {
                if (a == "--atoms") set(&Style::representation, static_cast<Representation>(choose(a, value(), {"balls", "sticks", "spheres", "lines", "none"})));
                else if (a == "--surface") set(&Style::surface, static_cast<SurfaceLook>(choose(a, value(), {"glass", "solid", "mesh"})));
                else if (a == "--opacity") set(&Style::opacity, number(0.05, 1));
                else if (a == "--colours" || a == "--colors") set(&Style::palette, static_cast<int>(number(1, static_cast<double>(palettes().size()))) - 1);
                else if (a == "--labels") set(&Style::labels, static_cast<LabelKind>(choose(a, value(), {"none", "elements", "numbers", "charges"})));
                else if (a == "--background") {
                    const int k = choose(a, value(), {"light", "dark", "white", "black", "studio"});
                    set(&Style::background, k < 2 ? Background::automatic : static_cast<Background>(k - 1));
                    if (k < 2) o.appearance = k ? "dark" : "light";
                } else if (a == "--bond-lengths") set(&Style::bond_lengths, true);
                else if (a == "--outlines") set(&Style::outlines, true);
                else if (a == "--axes") set(&Style::axes, true);
                else if (a == "--parallel") set(&Style::perspective, false);
                else if (a == "--no-shadows") set(&Style::occlusion, false);
                else if (a == "--no-depth-cue") set(&Style::depth_cue, false);
                else if (a == "--no-hydrogens") set(&Style::hydrogens, false);
                else throw std::invalid_argument("unknown option " + a);
            } else {
                o.files.push_back(a);
            }
        }
        if (!o.picture.empty() && o.files.size() != 1 && !o.help) throw std::invalid_argument("--picture needs one file");
    } catch (const std::exception& e) {
        o.error = e.what();
    }
    return o;
}

std::optional<FieldChoice> find_field(const Document& d, const std::string& wanted, const std::string& set) {
    const std::string name = lower(replace_all(wanted, "\xE2\x88\x92", "-"));
    if (name == "none") return std::nullopt;
    for (const DerivedField& f : derived_fields(d)) {
        if (name == "density" && f.choice.kind == FieldKind::density) return f.choice;
        if (name == "spin" && f.choice.kind == FieldKind::spin) return f.choice;
        if (name == "potential" && f.choice.kind == FieldKind::potential) return f.choice;
    }
    if (name == "density" || name == "spin" || name == "potential") return std::nullopt;
    if (d.orbitals.sets.empty()) {
        long k = 1;
        if (!name.empty() && !to_integer(name, k)) return std::nullopt;
        return k >= 1 && static_cast<std::size_t>(k) <= d.volumes.size() ? std::optional<FieldChoice>({FieldKind::volume, static_cast<int>(k) - 1, 0}) : std::nullopt;
    }
    int s = 0;
    long k;
    if (to_integer(set, k) && k >= 1 && static_cast<std::size_t>(k) <= d.orbitals.sets.size()) s = static_cast<int>(k) - 1;
    else if (!set.empty())
        for (std::size_t i = 0; i < d.orbitals.sets.size(); ++i) {
            const OrbitalSet& o = d.orbitals.sets[i];
            if ((lower(set) == "beta" && o.spin == OrbitalSet::Spin::beta) || (lower(set) == "natural" && o.natural)) s = static_cast<int>(i);
        }
    const OrbitalSet& o = d.orbitals.sets[static_cast<std::size_t>(s)];
    int homo = -1;
    for (std::size_t i = 0; i < o.orbitals.size(); ++i) {
        const std::string label = lower(replace_all(o.orbitals[i].label, "\xE2\x88\x92", "-"));
        if (label == "homo") homo = static_cast<int>(i);
        if (!name.empty() && (label == name || std::to_string(o.orbitals[i].number) == name)) return FieldChoice{FieldKind::orbital, s, static_cast<int>(i)};
    }
    if (!name.empty()) return std::nullopt;
    return FieldChoice{FieldKind::orbital, s, std::max(homo, 0)};
}

void write_file(const std::string& content, const std::string& path) {
    std::ofstream out(path, std::ios::binary);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.close();
    if (!out) throw std::runtime_error("“" + path + "” cannot be written");
}

int make_picture(const Options& o) {
    try {
        const auto d = std::make_shared<const Document>(read_file(o.files[0]));
        for (const std::string& w : d->warnings) std::fprintf(stderr, "psiview: %s\n", w.c_str());
        Viewer v;
        Style s = o.style;
        s.dark = o.appearance == "dark";
        v.set_style(s);
        v.set_viewport({640.0 * o.width / o.height, 640});
        v.set_document(d);
        const bool geometry_only = o.mode > 0 || o.frame > 0;
        std::optional<FieldChoice> choice = geometry_only ? std::nullopt : find_field(*d, o.show, o.set);
        if (!choice && !o.show.empty() && lower(o.show) != "none") throw ReadError("The file has no “" + o.show + "” to show.");
        if (choice) {
            // the potential is painted on the density
            const bool potential = choice->kind == FieldKind::potential;
            const SampledField f(d, potential ? FieldChoice{FieldKind::density, choice->a, 0} : *choice);
            SurfaceOptions so;
            so.level = o.isovalue > 0 ? o.isovalue : f.default_level();
            so.max_points = 1500000;
            auto surface = std::make_shared<Surface>(compute_surface(*f.field, f.survey, so));
            if (potential) paint_mesh(surface->positive, *make_field(*d, *choice));
            if (surface->positive.empty() && surface->negative.empty()) std::fprintf(stderr, "psiview: nothing reaches the isovalue %g (the largest value is %g)\n", so.level, f.survey.largest());
            if (!o.slice) {
                v.set_surface(surface, 0.05);
                v.reset_view(false);
            }
            if (o.slice) {
                SliceStyle ss;
                ss.level = so.level;
                ss.dark = v.dark_background();
                ss.positive = palettes()[static_cast<std::size_t>(s.palette)].positive;
                ss.negative = palettes()[static_cast<std::size_t>(s.palette)].negative;
                // of the potential itself, not of the density it is painted on
                const std::unique_ptr<Field> p = potential ? make_field(*d, *choice) : nullptr;
                if (potential) ss.level = 0.05;
                v.set_slice(std::make_shared<Slice>(compute_slice(p ? *p : *f.field, v.slice_plane(o.slice - 1, 0), 900)), ss);
            }
            std::printf("%s, isovalue %g", field_title(*d, *choice).c_str(), so.level);
            const double share = f.survey.enclosed(so.level);
            if (has(share)) std::printf(", encloses %.0f %%", 100 * share);
            std::printf("\n");
        }
        if (o.mode > 0) {
            if (static_cast<std::size_t>(o.mode) > d->vibrations.modes.size()) throw ReadError("The file has " + std::to_string(d->vibrations.modes.size()) + " normal modes.");
            v.show_mode(o.mode - 1);
            v.play_mode(false);
            v.reset_view(false);
        }
        if (o.frame > 0) {
            if (d->sequences.empty()) throw ReadError("The file has a single geometry.");
            v.show_frame(0, o.frame - 1, false);
            v.reset_view(false);
        }
        if (!o.view.empty()) {
            v.look_along(o.view.back() - 'x', o.view[0] == '-');
            for (double t = 0; v.advance(t); t += 0.1) {}
        }
        if (o.turn != 0 || o.tilt != 0) v.turn(o.turn * kPi / 180, o.tilt * kPi / 180);
        if (o.zoom != 1) v.zoom(o.zoom);
        PictureOptions p;
        const std::string name = lower(o.picture);
        p.format = ends_with(name, ".pdf") ? PictureFormat::pdf : (ends_with(name, ".svg") ? PictureFormat::svg : PictureFormat::png);
        p.ray = o.ray;
        p.width = o.width;
        p.height = o.height;
        if (o.centimetres > 0) p.millimetres = 10 * o.centimetres;
        if (o.ray || p.format != PictureFormat::png) {
            write_file(export_picture(freeze(v, static_cast<double>(o.width) / o.height, o.transparent), p), o.picture);
            return 0;
        }
        const OffScreen context;
        GLRenderer renderer;
        write_file(write_png(renderer.picture(v, o.width, o.height, o.transparent, renderer.software() ? 16 : 48), p.dots_per_inch), o.picture);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "psiview: %s\n", e.what());
        return 1;
    }
}
