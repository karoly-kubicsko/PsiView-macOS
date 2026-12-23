// Readers of structure files: XYZ, Gaussian and ORCA input, PDB, MOL/SDF, MOL2.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <set>

#include "psiview/chemistry.h"
#include "psiview/elements.h"
#include "psiview/readers.h"
#include "psiview/text.h"

namespace psiview {

namespace {

constexpr double kToBohr = 1.0 / kBohrInAngstrom;
constexpr long kMaxAtoms = 2000000;

// "C", "c", "C12", "CL", "Cl1", "C(Fragment=1)", "C-C_3", "6", "H1A" -> 6 ...; -1 if it is no element. `is_name`: the name of
// an atom in a residue, where HG and CD are a hydrogen and a carbon atom, not mercury and cadmium
int element_of(std::string_view label, bool is_name = false) {
    label = label.substr(0, label.find('('));
    const std::string low = lower(label);
    if (low == "bq" || low == "gh" || low == "x" || low == "xx" || low == "du" || low == "da" || starts_with(low, "bq") || ends_with(low, "-bq"))
        return 0;
    label = label.substr(0, label.find('-'));
    long Z;
    if (to_integer(label, Z)) return Z >= 0 && Z <= kElements ? static_cast<int>(Z) : -1;
    std::size_t n = 0;
    while (n < label.size() && std::isalpha(static_cast<unsigned char>(label[n]))) ++n;
    if (n == 0) return -1;
    if (n >= 2) {
        // two letters as in the periodic table: the second one in lower case decides, else the pair if nothing follows it
        const int two = atomic_number(label.substr(0, 2));
        if (two && std::islower(static_cast<unsigned char>(label[1]))) return two;
        if (two && label.size() == 2 && !(is_name && (two == 67 || two == 72 || two == 80 || two == 48 || two == 58))) return two;
    }
    const int one = atomic_number(label.substr(0, 1));
    if (one) return one;
    const int two = n >= 2 ? atomic_number(label.substr(0, 2)) : 0;
    return two ? two : -1;
}

// An energy in the comment line of an XYZ file: "E = -76.02", "energy=-76.02", "... E -76.02" (ORCA)
double energy_in(std::string_view comment) {
    const std::string s = lower(comment);
    static const char* const keys[] = {"energy", "e(", "etot", "e"};
    for (const char* key : keys) {
        const std::string_view k(key);
        for (std::size_t p = s.find(k); p != std::string::npos; p = s.find(k, p + 1)) {
            if (p > 0 && (std::isalnum(static_cast<unsigned char>(s[p - 1])) || s[p - 1] == '.' || s[p - 1] == '_')) continue;
            std::size_t q = p + k.size();
            if (k == "e(") {
                q = s.find(')', q);
                if (q == std::string::npos) continue;
                ++q;
            } else if (k == "e" && q < s.size() && std::isalnum(static_cast<unsigned char>(s[q]))) {
                continue;
            }
            while (q < s.size() && (s[q] == ' ' || s[q] == '=' || s[q] == ':' || s[q] == '"')) ++q;
            std::size_t e = q;
            while (e < s.size() && (std::isdigit(static_cast<unsigned char>(s[e])) || std::strchr("+-.e", s[e]))) ++e;
            double x = 0;
            if (e > q && s.substr(q, e - q).find('.') != std::string::npos && to_number(s.substr(q, e - q), x)) return x;
        }
    }
    return kNone;
}

void add_atom(Document& d, int Z, const Vec3& r, std::string label = {}, double charge = kNone) {
    if (d.atoms.size() >= static_cast<std::size_t>(kMaxAtoms)) throw ReadError("The file has too many atoms.");
    if (label == element_symbol(Z)) label.clear();
    d.atoms.push_back({Z, std::move(label), charge});
    d.positions.push_back(r);
}

// Frames that belong to the molecule of the first one become a sequence.
void add_frames(Document& d, std::vector<Frame> frames, std::size_t skipped, const char* title) {
    if (skipped)
        d.warnings.push_back(std::to_string(skipped) + (skipped == 1 ? " structure" : " structures") +
                             " of the file with other atoms than the first one " + (skipped == 1 ? "is" : "are") + " not shown.");
    if (frames.size() < 2) return;
    Sequence s;
    s.kind = Sequence::Kind::trajectory;
    s.title = title;
    for (std::size_t k = 0; k < frames.size(); ++k)
        if (frames[k].label.empty()) frames[k].label = "Frame " + std::to_string(k + 1);
    s.frames = std::move(frames);
    d.sequences.push_back(std::move(s));
}

bool same_elements(const std::vector<Atom>& a, const std::vector<int>& Z) {
    if (a.size() != Z.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].Z != Z[i]) return false;
    return true;
}

}  // namespace

// ------------------------------------------------------------------------------------------- XYZ

Document read_xyz(const std::string& text) {
    Document d;
    d.format = "XYZ";
    Lines L(text);
    std::vector<Frame> frames;
    std::size_t skipped = 0;
    while (true) {
        while (!L.end() && blank(L.current())) L.next();
        if (L.end()) break;
        const auto head = fields(L.current());
        long n = 0;
        if (!to_integer(head[0], n) || n < 1) {
            if (frames.empty()) throw ReadError("An XYZ file starts with the number of atoms (" + L.here() + ").");
            d.warnings.push_back("The file is damaged at " + L.here() + ": the structures before it are shown.");
            break;
        }
        if (n > kMaxAtoms) throw ReadError("The file has too many atoms (" + L.here() + ").");
        L.next();
        const std::string comment(trim(L.next()));
        // extended XYZ: where the element and the position are
        std::size_t species = 0, position = 1;
        const auto prop = lower(comment).find("properties=");
        if (prop != std::string::npos) {
            std::string_view p(comment);
            p.remove_prefix(prop + 11);
            if (!p.empty() && p.front() == '"') p.remove_prefix(1);
            p = p.substr(0, p.find_first_of(" \""));
            std::vector<std::string> parts;
            std::string cur;
            for (char c : p) {
                if (c == ':') {
                    parts.push_back(cur);
                    cur.clear();
                } else {
                    cur += c;
                }
            }
            parts.push_back(cur);
            std::size_t column = 0;
            for (std::size_t k = 0; k + 2 < parts.size(); k += 3) {
                long width = 0;
                if (!to_integer(parts[k + 2], width) || width < 1) break;
                const std::string name = lower(parts[k]);
                if (name == "species" || name == "element" || name == "z") species = column;
                if (name == "pos" || name == "positions") position = column;
                column += static_cast<std::size_t>(width);
            }
        }
        Frame f;
        std::vector<int> Z;
        std::vector<std::string> labels;
        f.positions.reserve(static_cast<std::size_t>(std::min(n, 100000L)));
        bool broken = false;
        for (long i = 0; i < n; ++i) {
            const auto v = fields(L.current());
            double x = 0, y = 0, z = 0;
            const bool good = !L.end() && v.size() >= position + 3 && v.size() > species && to_number(v[position], x) &&
                              to_number(v[position + 1], y) && to_number(v[position + 2], z);
            const int e = good ? element_of(v[species]) : -1;
            if (!good || e < 0) {
                const std::string where = L.end() ? "the file ends after " + std::to_string(i) + " of " + std::to_string(n) + " atoms"
                                          : !good ? L.here() + ": expected “symbol x y z”"
                                                  : L.here() + ": “" + std::string(v[species]) + "” is not an element";
                if (frames.empty()) throw ReadError("The XYZ file cannot be read: " + where + ".");
                d.warnings.push_back("The last structure is incomplete and left out (" + where + ").");
                broken = true;
                break;
            }
            Z.push_back(e);
            labels.emplace_back(v[species]);
            f.positions.push_back(Vec3{x, y, z} * kToBohr);
            L.next();
        }
        if (broken) break;
        f.energy = energy_in(comment);
        if (frames.empty()) {
            for (std::size_t i = 0; i < Z.size(); ++i) add_atom(d, Z[i], f.positions[i], labels[i]);
            d.title = prop == std::string::npos ? plain_title(comment) : "";
            frames.push_back(std::move(f));
        } else if (same_elements(d.atoms, Z)) {
            frames.push_back(std::move(f));
        } else {
            ++skipped;
        }
    }
    if (frames.empty()) throw ReadError("The file is empty.");
    add_frames(d, std::move(frames), skipped, "Trajectory");
    return d;
}

// ------------------------------------------------------------------------------------------- Gaussian input

namespace {

// A line of a Z-matrix placed relative to the atoms before it.
struct ZLine {
    int Z = 0;
    std::string label;
    int ref[3] = {-1, -1, -1};
    std::string value[3];
};

std::vector<Vec3> place_zmatrix(const std::vector<ZLine>& z, const std::map<std::string, double>& variables, double to_bohr) {
    const auto value = [&](const std::string& s, const char* what, std::size_t line) {
        double x;
        if (to_number(s, x)) return x;
        const bool negative = !s.empty() && s[0] == '-';
        const auto it = variables.find(lower(negative ? s.substr(1) : s));
        if (it == variables.end())
            throw ReadError("The Z-matrix has no value for the " + std::string(what) + " “" + s + "” of atom " + std::to_string(line + 1) + ".");
        return negative ? -it->second : it->second;
    };
    std::vector<Vec3> p;
    for (std::size_t i = 0; i < z.size(); ++i) {
        if (i == 0) {
            p.push_back({});
            continue;
        }
        const double r = value(z[i].value[0], "distance", i) * to_bohr;
        const Vec3 a = p[static_cast<std::size_t>(z[i].ref[0])];
        if (i == 1) {
            p.push_back(a + Vec3{0, 0, r});
            continue;
        }
        const double t = value(z[i].value[1], "angle", i) * kPi / 180;
        const Vec3 b = p[static_cast<std::size_t>(z[i].ref[1])], u = normalized(b - a);
        if (i == 2) {
            p.push_back(a + (u * std::cos(t) + perpendicular(u) * std::sin(t)) * r);
            continue;
        }
        const double f = value(z[i].value[2], "dihedral angle", i) * kPi / 180;
        const Vec3 c = p[static_cast<std::size_t>(z[i].ref[2])];
        Vec3 v = (c - b) - u * dot(c - b, u);
        v = length(v) > 1e-6 ? normalized(v) : perpendicular(u);
        const Vec3 w = cross(v, u);   // right-handed about the axis from a to b
        p.push_back(a + (u * std::cos(t) + (v * std::cos(f) + w * std::sin(f)) * std::sin(t)) * r);
    }
    return p;
}

}  // namespace

Document read_gaussian_input(const std::string& text) {
    Document d;
    d.format = "Gaussian input";
    // "!" starts a comment; a line that is only a comment does not end a section
    std::vector<std::string> kept;
    {
        const Lines raw(text);
        for (std::size_t i = 0; i < raw.count(); ++i) {
            const auto bang = raw[i].find('!');
            const std::string_view s = raw[i].substr(0, bang);
            if (bang != std::string_view::npos && blank(s)) continue;
            kept.emplace_back(s);
        }
    }
    std::size_t i = 0;
    const auto line = [&](std::size_t k) { return k < kept.size() ? std::string_view(kept[k]) : std::string_view{}; };
    while (i < kept.size() && (blank(line(i)) || trim(line(i))[0] == '%')) ++i;
    if (i >= kept.size() || trim(line(i))[0] != '#') throw ReadError("This is not a Gaussian input file: the route section (# …) is missing.");
    std::string route;
    while (i < kept.size() && !blank(line(i))) route += " " + lower(trim(line(i++)));
    if (contains(route, "allcheck") || contains(route, "geom=check") || contains(route, "geom(check"))
        throw ReadError("The input file takes its geometry from a checkpoint file: it contains no coordinates.");
    for (const auto f : fields(route))
        if (contains(f, "/") && !contains(f, "=")) d.level = std::string(f.substr(f[0] == '#' ? 1 : 0));
    const bool atomic_units = contains(route, "units=au") || contains(route, "units(au") || contains(route, "bohr");
    const double unit = atomic_units ? 1.0 : kToBohr;
    while (i < kept.size() && blank(line(i))) ++i;
    std::string title;
    while (i < kept.size() && !blank(line(i))) title += (title.empty() ? "" : " ") + std::string(trim(line(i++)));
    d.title = plain_title(title);
    while (i < kept.size() && blank(line(i))) ++i;
    {
        const auto f = fields(line(i));
        long q, m;
        if (f.size() < 2 || !to_integer(f[0], q) || !to_integer(f[1], m) || m < 1 || std::labs(q) > 1000 || m > 1000)
            throw ReadError("The line with the charge and the multiplicity is missing.");
        d.charge = static_cast<int>(q);
        d.multiplicity = static_cast<int>(m);
        d.has_charge = true;
        ++i;
    }
    std::vector<ZLine> z;
    bool cartesian = true;
    std::map<std::string, int> names;
    // the values of a Z-matrix may follow such a heading instead of a blank line
    const auto heading = [&](std::size_t k) {
        const std::string s = lower(trim(line(k)));
        return starts_with(s, "variables") || starts_with(s, "constants");
    };
    for (; i < kept.size() && !blank(line(i)) && !heading(i); ++i) {
        const auto f = fields(line(i));
        const int Z = element_of(f[0]);
        if (Z < 0) throw ReadError("“" + std::string(f[0]) + "” is not an element.");
        std::vector<double> x;
        for (std::size_t k = 1; k < f.size(); ++k) {
            double v;
            if (!to_number(f[k], v)) break;
            x.push_back(v);
        }
        if (z.empty() && d.atoms.empty()) cartesian = x.size() >= 3;   // a Z-matrix starts with the symbol alone
        if (cartesian) {
            // "symbol x y z" or "symbol freeze-code x y z"
            if (x.size() >= 4 && !contains(f[1], ".")) x.erase(x.begin());
            if (x.size() < 3) throw ReadError("Expected “symbol x y z” for atom " + std::to_string(d.atoms.size() + 1) + ".");
            add_atom(d, Z, Vec3{x[0], x[1], x[2]} * unit, std::string(f[0].substr(0, f[0].find('('))));
            continue;
        }
        ZLine a;
        a.Z = Z;
        a.label = std::string(f[0]);
        const std::size_t want = std::min<std::size_t>(z.size(), 3);
        if (f.size() < 1 + 2 * want) throw ReadError("The Z-matrix line of atom " + std::to_string(z.size() + 1) + " is incomplete.");
        for (std::size_t k = 0; k < want; ++k) {
            long r;
            if (to_integer(f[1 + 2 * k], r)) a.ref[k] = static_cast<int>(r) - 1;
            else if (const auto it = names.find(lower(f[1 + 2 * k])); it != names.end()) a.ref[k] = it->second;
            if (a.ref[k] < 0 || a.ref[k] >= static_cast<int>(z.size()))
                throw ReadError("The Z-matrix line of atom " + std::to_string(z.size() + 1) + " refers to an atom that is not placed yet.");
            a.value[k] = std::string(f[2 + 2 * k]);
        }
        names.emplace(lower(f[0]), static_cast<int>(z.size()));
        z.push_back(a);
    }
    if (!cartesian) {
        std::map<std::string, double> variables;
        for (int section = 0; section < 2 && i < kept.size(); ++section) {   // variables, then constants
            while (i < kept.size() && blank(line(i))) ++i;
            for (; i < kept.size() && !blank(line(i)); ++i) {
                if (heading(i)) continue;
                const std::string s = replace_all(std::string(line(i)), "=", " ");
                const auto f = fields(s);
                double v;
                if (f.size() < 2 || !to_number(f[1], v)) break;
                variables[lower(f[0])] = v;
            }
        }
        const std::vector<Vec3> p = place_zmatrix(z, variables, unit);
        for (std::size_t k = 0; k < z.size(); ++k) add_atom(d, z[k].Z, p[k], z[k].label);
    }
    // dummy atoms help to place the others and are not shown
    if (contains(route, "connectivity")) {
        while (i < kept.size() && blank(line(i))) ++i;
        for (; i < kept.size() && !blank(line(i)); ++i) {
            const auto f = fields(line(i));
            long a, b;
            if (f.empty() || !to_integer(f[0], a)) break;
            for (std::size_t k = 1; k + 1 < f.size(); k += 2) {
                double order;
                if (!to_integer(f[k], b) || !to_number(f[k + 1], order)) break;
                if (a < 1 || b < 1 || a == b || std::max(a, b) > static_cast<long>(d.atoms.size())) continue;
                const int o = order > 1.2 && order < 1.8 ? 4 : static_cast<int>(clamp(std::lround(order), 1, 3));
                d.bonds.push_back({static_cast<int>(std::min(a, b)) - 1, static_cast<int>(std::max(a, b)) - 1, o});
                d.bonds_in_file = true;
            }
        }
    }
    return d;
}

// ------------------------------------------------------------------------------------------- ORCA, ΨLab input

Document read_orca_input(const std::string& text) {
    Document d;
    d.format = "ORCA input";
    Lines L(text);
    std::string method, basis;
    bool in_bohr = false;   // the keyword "! Bohrs", on any of the keyword lines
    for (std::size_t k = 0; k < L.count(); ++k)
        if (const std::string s = lower(trim(L[k])); starts_with(s, "!")) in_bohr = in_bohr || contains_word(s.substr(0, s.find('#')), "bohrs");
    while (!L.end()) {
        const std::string_view s = trim(L.next());
        if (s.empty()) continue;
        if (s[0] == '#') {
            if (contains(s, "ΨLab")) d.format = "ΨLab input";
            continue;
        }
        const auto eq = s.find('=');
        if (eq != std::string_view::npos && s[0] != '*' && s[0] != '%') {
            const std::string key = lower(trim(s.substr(0, eq)));
            const std::string value(trim(s.substr(eq + 1, s.find('#', eq) == std::string_view::npos ? s.npos : s.find('#', eq) - eq - 1)));
            if (key == "method") method = value;
            if (key == "basis") basis = value;
            if (key == "title") d.title = plain_title(value);
            if (key == "method" || key == "molecule" || key == "job") d.format = "ΨLab input";
        }
        if (starts_with(lower(s), "%coords")) {
            // %coords ... Charge 0 ... Mult 1 ... coords ... end end
            bool reading = false, bohr = in_bohr;
            while (!L.end()) {
                const auto v = fields(L.next());
                if (v.empty()) continue;
                const std::string key = lower(v[0]);
                long n;
                double x, y, z;
                if (!reading && key == "charge" && v.size() > 1 && to_integer(v[1], n)) {
                    d.charge = static_cast<int>(n);
                    d.has_charge = true;
                } else if (!reading && key == "mult" && v.size() > 1 && to_integer(v[1], n)) d.multiplicity = static_cast<int>(std::max(1L, n));
                else if (!reading && key == "units" && v.size() > 1) bohr = starts_with(lower(v[1]), "b");
                else if (!reading && key == "coords") reading = true;
                else if (key == "end") break;
                else if (reading) {
                    if (v.size() < 4 || !to_number(v[1], x) || !to_number(v[2], y) || !to_number(v[3], z) || element_of(v[0]) < 0)
                        throw ReadError("Expected “symbol x y z” in line " + std::to_string(L.at) + ".");
                    add_atom(d, element_of(v[0]), Vec3{x, y, z} * (bohr ? 1.0 : kToBohr));
                }
            }
            break;
        }
        if (s[0] != '*') continue;
        const auto f = fields(s.substr(1));
        if (f.empty() || lower(f[0]) != "xyz") {
            if (!f.empty() && lower(f[0]) == "xyzfile") throw ReadError("The input file takes its coordinates from another file; open that XYZ file.");
            continue;
        }
        long q = 0, m = 1;
        if (f.size() >= 3 && to_integer(f[1], q) && to_integer(f[2], m) && m >= 1 && m < 1000 && std::labs(q) < 1000) {
            d.charge = static_cast<int>(q);
            d.multiplicity = static_cast<int>(m);
            d.has_charge = true;
        }
        while (!L.end()) {
            const std::string_view a = trim(L.next());
            if (a.empty()) continue;
            if (a[0] == '*') break;
            const auto v = fields(a);
            double x, y, z;
            if (v.size() < 4 || !to_number(v[1], x) || !to_number(v[2], y) || !to_number(v[3], z) || element_of(v[0]) < 0)
                throw ReadError("Expected “symbol x y z” in line " + std::to_string(L.at) + ".");
            add_atom(d, element_of(v[0]), Vec3{x, y, z} * (in_bohr ? 1.0 : kToBohr));
        }
        break;
    }
    if (d.atoms.empty()) throw ReadError("The input file contains no coordinates (* xyz charge multiplicity … *).");
    if (!method.empty() && !basis.empty()) d.level = method + "/" + basis;
    return d;
}

// ------------------------------------------------------------------------------------------- PDB

Document read_pdb(const std::string& text) {
    Document d;
    d.format = "PDB";
    Lines L(text);
    std::vector<Frame> frames;
    Frame cur;
    std::vector<int> Z;
    std::map<long, int> serial;       // of the first model
    std::vector<Bond> connect;
    std::map<std::pair<int, int>, int> count;
    std::set<std::string_view> records;   // the models of a file may repeat their CONECT records
    std::size_t skipped = 0;
    std::string title;
    const auto column = [](std::string_view s, std::size_t a, std::size_t b) {
        return s.size() > a ? trim(s.substr(a, std::min(b, s.size()) - a)) : std::string_view{};
    };
    const auto finish = [&] {
        if (cur.positions.empty()) return;
        if (frames.empty() || same_elements(d.atoms, Z)) frames.push_back(cur);
        else ++skipped;
        cur = {};
        Z.clear();
    };
    while (!L.end()) {
        const std::string_view s = L.next();
        if (starts_with(s, "ATOM") || starts_with(s, "HETATM")) {
            const std::string_view alt = column(s, 16, 17);
            if (!alt.empty() && alt != "A" && alt != "1") continue;   // the first of alternative positions
            double x, y, z;
            if (!to_number(column(s, 30, 38), x) || !to_number(column(s, 38, 46), y) || !to_number(column(s, 46, 54), z))
                throw ReadError("The coordinates in line " + std::to_string(L.at) + " of the PDB file cannot be read.");
            const std::string_view name = column(s, 12, 16);
            int e = atomic_number(column(s, 76, 78));
            if (!e) {
                // the element is right-aligned in columns 13-14 of the name: " CA " is C-alpha, "CA  " calcium
                const std::string_view two = s.size() > 14 ? s.substr(12, 2) : std::string_view{};
                if (!two.empty() && std::isalpha(static_cast<unsigned char>(two[0])) && two[0] != 'H') e = atomic_number(trim(two));
                std::string_view n = name;
                while (!n.empty() && std::isdigit(static_cast<unsigned char>(n.front()))) n.remove_prefix(1);
                if (!e && !n.empty()) e = atomic_number(n.substr(0, 1));
            }
            Z.push_back(e);
            cur.positions.push_back(Vec3{x, y, z} * kToBohr);
            if (frames.empty()) {
                long number;
                if (to_integer(column(s, 6, 11), number)) serial.emplace(number, static_cast<int>(d.atoms.size()));
                add_atom(d, e, cur.positions.back(), std::string(name));
            }
        } else if (starts_with(s, "ENDMDL")) {
            finish();
        } else if (starts_with(s, "CONECT")) {
            long a = 0, b = 0;
            if (!records.insert(s).second || !to_integer(column(s, 6, 11), a) || !serial.count(a)) continue;
            for (std::size_t c = 11; c < 31; c += 5) {
                if (!to_integer(column(s, c, c + 5), b) || !serial.count(b) || a == b) continue;
                ++count[{std::min(serial[a], serial[b]), std::max(serial[a], serial[b])}];
            }
        } else if (starts_with(s, "TITLE")) {
            title += (title.empty() ? "" : " ") + std::string(column(s, 10, 80));
        } else if (starts_with(s, "COMPND") && title.empty()) {
            const std::string_view c = column(s, 10, 80);
            if (!contains(c, ":")) title = std::string(c);
        }
    }
    finish();
    if (frames.empty()) throw ReadError("The PDB file contains no atoms.");
    d.title = title;
    if (!count.empty()) {
        // CONECT lists a double bond twice in each direction; proteins list only their unusual bonds
        d.bonds = find_bonds(d.atoms, d.positions, false);
        for (const auto& [pair, n] : count) {
            const Bond b{pair.first, pair.second, 1};
            if (std::find_if(d.bonds.begin(), d.bonds.end(), [&](const Bond& x) { return x.a == b.a && x.b == b.b; }) == d.bonds.end())
                d.bonds.push_back(b);
        }
        d.bonds_in_file = true;
        find_bond_orders(d.atoms, d.positions, d.bonds);
        for (Bond& b : d.bonds) {
            const auto it = count.find({b.a, b.b});
            if (it != count.end() && it->second >= 4 && d.atoms[static_cast<std::size_t>(b.a)].Z != 1 && d.atoms[static_cast<std::size_t>(b.b)].Z != 1)
                b.order = std::min(3, it->second / 2);
        }
    }
    add_frames(d, std::move(frames), skipped, "Models");
    return d;
}

// ------------------------------------------------------------------------------------------- MOL, SDF

Document read_mol(const std::string& text) {
    Document d;
    d.format = "MDL Molfile";
    Lines L(text);
    std::vector<Frame> frames;
    std::size_t skipped = 0;
    static const int kCharges[] = {0, 3, 2, 1, 0, -1, -2, -3};
    while (!L.end()) {
        // the records of an SDF file end with $$$$
        const std::size_t begin = L.at;
        std::size_t rest = begin;
        while (rest < L.count() && blank(L[rest])) ++rest;
        if (rest >= L.count()) break;
        const std::string title(trim(L[begin]));
        L.at = begin + 3;
        const std::string_view counts = L.next();
        Frame f;
        std::vector<int> Z;
        std::vector<Bond> bonds;
        int charge = 0;
        const auto fail = [&](const std::string& what) { return ReadError("The MOL file cannot be read: " + what + " (line " + std::to_string(L.at) + ")."); };
        const auto bond_order = [](long t) { return t == 4 || t == 5 ? 4 : static_cast<int>(clamp(static_cast<double>(t), 1, 3)); };
        if (contains(counts, "V3000")) {
            while (!L.end()) {
                std::string s(trim(L.next()));
                if (starts_with(s, "M  END") || starts_with(s, "$$$$")) break;
                if (!starts_with(s, "M  V30")) continue;
                s = std::string(trim(std::string_view(s).substr(6)));
                while (!s.empty() && s.back() == '-' && !L.end()) {   // a continued line
                    s.pop_back();
                    s += trim(L.next().substr(std::min<std::size_t>(6, L[L.at - 1].size())));
                }
                if (starts_with(s, "BEGIN ATOM"))
                    while (!L.end()) {
                        const auto v = fields(L.next());
                        if (v.size() < 4 || v[2] == "END") break;
                        double x, y, z;
                        if (v.size() < 7 || !to_number(v[4], x) || !to_number(v[5], y) || !to_number(v[6], z)) throw fail("expected an atom");
                        Z.push_back(std::max(0, element_of(v[3])));
                        f.positions.push_back(Vec3{x, y, z} * kToBohr);
                        for (const auto w : v) {
                            long q;
                            if (starts_with(w, "CHG=") && to_integer(w.substr(4), q)) charge += static_cast<int>(q);
                        }
                    }
                if (starts_with(s, "BEGIN BOND"))
                    while (!L.end()) {
                        const auto v = fields(L.next());
                        if (v.size() < 4 || v[2] == "END") break;
                        long t, a, b;
                        if (v.size() < 6 || !to_integer(v[3], t) || !to_integer(v[4], a) || !to_integer(v[5], b)) throw fail("expected a bond");
                        bonds.push_back({static_cast<int>(a) - 1, static_cast<int>(b) - 1, bond_order(t)});
                    }
            }
        } else {
            const auto three = [&](std::string_view s, std::size_t k) {
                long n = -1;
                return s.size() >= 3 * k + 3 && to_integer(trim(s.substr(3 * k, 3)), n) ? n : -1L;
            };
            const long na = three(counts, 0), nb = three(counts, 1);
            if (na < 0 || nb < 0) {
                if (frames.empty()) throw fail("the line with the numbers of atoms and bonds is missing");
                break;
            }
            for (long i = 0; i < na; ++i) {
                const std::string_view s = L.next();
                const auto v = fields(s);
                double x, y, z;
                if (v.size() < 4 || !to_number(v[0], x) || !to_number(v[1], y) || !to_number(v[2], z)) throw fail("expected an atom");
                Z.push_back(std::max(0, element_of(v[3])));
                f.positions.push_back(Vec3{x, y, z} * kToBohr);
                long q = 0;
                if (s.size() >= 39 && to_integer(trim(s.substr(36, 3)), q) && q >= 0 && q < 8) charge += kCharges[q];
            }
            for (long i = 0; i < nb; ++i) {
                const std::string_view s = L.next();
                const long a = three(s, 0), b = three(s, 1), t = three(s, 2);
                if (a < 1 || b < 1) throw fail("expected a bond");
                bonds.push_back({static_cast<int>(a) - 1, static_cast<int>(b) - 1, bond_order(t)});
            }
            bool first = true;
            while (!L.end() && !starts_with(L.current(), "M  END") && !starts_with(L.current(), "$$$$")) {
                const std::string_view s = L.next();
                if (!starts_with(s, "M  CHG")) continue;
                if (first) charge = 0;   // replaces the charges of the atom lines
                first = false;
                const auto v = fields(s.substr(6));
                for (std::size_t k = 2; k < v.size(); k += 2) {
                    long q;
                    if (to_integer(v[k], q)) charge += static_cast<int>(q);
                }
            }
        }
        while (!L.end() && !starts_with(L.next(), "$$$$")) {}
        if (frames.empty()) {
            if (f.positions.empty()) throw ReadError("The file contains no atoms.");
            for (std::size_t i = 0; i < Z.size(); ++i) add_atom(d, Z[i], f.positions[i]);
            for (Bond b : bonds) {
                if (b.a > b.b) std::swap(b.a, b.b);
                if (b.a < 0 || b.a == b.b || b.b >= static_cast<int>(Z.size())) throw ReadError("The bond table refers to atoms that do not exist.");
                d.bonds.push_back(b);
            }
            d.bonds_in_file = !d.bonds.empty();
            d.title = title;
            d.charge = charge;
            f.label = title;
            frames.push_back(std::move(f));
        } else if (same_elements(d.atoms, Z)) {
            f.label = title;
            frames.push_back(std::move(f));
        } else {
            ++skipped;
        }
    }
    if (frames.empty()) throw ReadError("The file contains no molecule.");
    bool same = true;
    for (const Frame& f : frames) same = same && f.label == frames[0].label;
    if (same)
        for (Frame& f : frames) f.label.clear();
    add_frames(d, std::move(frames), skipped, "Structures");
    return d;
}

// ------------------------------------------------------------------------------------------- MOL2

Document read_mol2(const std::string& text) {
    Document d;
    d.format = "Tripos MOL2";
    Lines L(text);
    bool done = false;
    std::map<long, int> index;
    while (!L.end() && !done) {
        const std::string_view s = trim(L.next());
        if (s == "@<TRIPOS>MOLECULE") {
            if (!d.atoms.empty()) break;   // the first molecule of the file
            d.title = std::string(trim(L.next()));
            if (d.title == "*****") d.title.clear();
        } else if (s == "@<TRIPOS>ATOM") {
            while (!L.end() && !starts_with(trim(L.current()), "@")) {
                const auto v = fields(L.next());
                if (v.empty() || v[0][0] == '#') continue;
                long id;
                double x, y, z, q = kNone;
                if (v.size() < 6 || !to_integer(v[0], id) || !to_number(v[2], x) || !to_number(v[3], y) || !to_number(v[4], z))
                    throw ReadError("The MOL2 file cannot be read: expected an atom (line " + std::to_string(L.at) + ").");
                if (v.size() >= 9) to_number(v[8], q);
                index[id] = static_cast<int>(d.atoms.size());
                const std::string_view type = v[5].substr(0, v[5].find('.'));
                const int Z = atomic_number(type);
                add_atom(d, Z ? Z : std::max(0, element_of(v[1], true)), Vec3{x, y, z} * kToBohr, std::string(v[1]), q);
            }
        } else if (s == "@<TRIPOS>BOND") {
            while (!L.end() && !starts_with(trim(L.current()), "@")) {
                const auto v = fields(L.next());
                if (v.empty() || v[0][0] == '#') continue;
                long a, b, o;
                if (v.size() < 4 || !to_integer(v[1], a) || !to_integer(v[2], b) || !index.count(a) || !index.count(b) || a == b)
                    throw ReadError("The MOL2 file cannot be read: expected a bond (line " + std::to_string(L.at) + ").");
                const int order = v[3] == "ar" ? 4 : (to_integer(v[3], o) && o >= 1 && o <= 3 ? static_cast<int>(o) : 1);
                d.bonds.push_back({std::min(index[a], index[b]), std::max(index[a], index[b]), order});
                d.bonds_in_file = true;
            }
        }
    }
    if (d.atoms.empty()) throw ReadError("The MOL2 file contains no atoms.");
    return d;
}

}  // namespace psiview
