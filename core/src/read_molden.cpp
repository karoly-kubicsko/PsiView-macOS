// Molden files, with the dialects of the programs that write them.
#include <algorithm>
#include <cmath>
#include <map>

#include "psiview/elements.h"
#include "psiview/readers.h"
#include "psiview/text.h"

namespace psiview {

namespace {

constexpr double kToBohr = 1.0 / kBohrInAngstrom;

int angular_momentum(std::string_view s) {
    static const std::string letters = "spdfghi";
    if (s.size() != 1) return -1;
    const auto p = letters.find(lower(s));
    return p == std::string::npos ? -1 : static_cast<int>(p);
}

struct RawShell {
    int atom = 0, l = 0;
    std::vector<double> exponents, coefficients;   // as in the file
};

double double_factorial(int n) {   // (2n-1)!!
    double r = 1;
    for (int k = 2 * n - 1; k > 1; k -= 2) r *= k;
    return r;
}

// How a program may have meant the numbers in its file.
struct Dialect {
    const char* name;
    // coefficients of normalised primitives; with the norms already in; short of a factor sqrt((2l-1)!!)
    enum Primitives { normalised, raw, turbomole } primitives;
    bool contraction;               // contracted functions are normalised by the reader
    // the norm of the Cartesian functions x^i y^j z^k: each 1; that of x^l (xy has then 1/sqrt 3); that of xyz...
    // (xx has then sqrt 3); or `each` applied the wrong way round
    enum Cartesian { each, as_xl, as_product, inverse } cartesian;
    bool orca_signs;                // f(+-3), g(+-3), g(+-4), h(+-3), h(+-4) with the opposite sign
};

}  // namespace

FunctionOrder molden_order(int l, bool pure, bool gaussian) {
    FunctionOrder o;
    if (pure) {
        if (l == 1) {   // x, y, z
            o.place = {2, 0, 1};
        } else {
            for (int k = 0; k < 2 * l + 1; ++k) {
                const int m = k == 0 ? 0 : (k % 2 ? (k + 1) / 2 : -k / 2);
                o.place.push_back(m + l);
            }
        }
    } else {
        std::vector<std::array<int, 3>> list;
        switch (l) {
            case 0: list = {{0, 0, 0}}; break;
            case 1: list = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}; break;
            case 2: list = {{2, 0, 0}, {0, 2, 0}, {0, 0, 2}, {1, 1, 0}, {1, 0, 1}, {0, 1, 1}}; break;
            case 3:
                list = {{3, 0, 0}, {0, 3, 0}, {0, 0, 3}, {1, 2, 0}, {2, 1, 0}, {2, 0, 1}, {1, 0, 2}, {0, 1, 2}, {0, 2, 1}, {1, 1, 1}};
                break;
            case 4:
                if (!gaussian) {
                    list = {{4, 0, 0}, {0, 4, 0}, {0, 0, 4}, {3, 1, 0}, {3, 0, 1}, {1, 3, 0}, {0, 3, 1}, {1, 0, 3},
                            {0, 1, 3}, {2, 2, 0}, {2, 0, 2}, {0, 2, 2}, {2, 1, 1}, {1, 2, 1}, {1, 1, 2}};
                    break;
                }
                [[fallthrough]];
            default:
                // zzzz, yzzz, yyzz, yyyz, yyyy, xzzz, xyzz, ... xxxx
                for (int x = 0; x <= l; ++x)
                    for (int y = 0; y <= l - x; ++y) list.push_back({x, y, l - x - y});
        }
        const auto& ours = cartesian_powers(l);
        for (const auto& p : list) o.place.push_back(static_cast<int>(std::find(ours.begin(), ours.end(), p) - ours.begin()));
    }
    o.factor.assign(o.place.size(), 1.0);
    return o;
}

Document read_molden(const std::string& text) {
    Document d;
    d.format = "Molden";
    Lines L(text);
    std::vector<RawShell> shells;
    bool pure_d = false, pure_f = false, pure_g = false, pure_h = false;
    struct RawOrbital {
        Orbital info;
        bool beta = false;
        std::vector<std::pair<int, double>> c;
    };
    std::vector<RawOrbital> orbitals;
    std::vector<int> file_number;         // the atoms' numbers in the file
    std::vector<Vec3> mode_geometry;
    std::vector<double> frequencies, intensities;
    std::vector<std::vector<Vec3>> modes;
    std::vector<double> energies;
    std::vector<Frame> frames;
    std::string title, all_titles;
    bool has_core = false;

    const auto section = [&]() -> std::string {   // "[atoms]", "" if the line starts none
        const std::string_view s = trim(L.current());
        if (s.empty() || s[0] != '[') return {};
        const auto e = s.find(']');
        return e == std::string_view::npos ? std::string{} : lower(s.substr(0, e + 1));
    };
    const auto in_section = [&] { return !L.end() && section().empty(); };

    while (!L.end()) {
        const std::string name = section();
        const std::string option = name.empty() ? "" : lower(trim(trim(L.current()).substr(name.size())));
        L.next();
        if (name.empty()) continue;
        if (name == "[title]") {
            while (in_section()) {
                const std::string_view s = trim(L.next());
                if (s.empty()) continue;
                all_titles += std::string(s) + "\n";
                if (title.empty()) title = std::string(s);
            }
        } else if (name == "[molden format]") {
            all_titles += option + "\n";
            while (in_section()) all_titles += std::string(trim(L.next())) + "\n";
        } else if (name == "[atoms]") {
            const double unit = contains(option, "ang") ? kToBohr : 1.0;
            while (in_section()) {
                const auto f = fields(L.next());
                if (f.empty()) continue;
                long number, Z;
                double x, y, z;
                if (f.size() < 6 || !to_integer(f[1], number) || !to_integer(f[2], Z) || !to_number(f[3], x) || !to_number(f[4], y) ||
                    !to_number(f[5], z))
                    throw ReadError("The atoms of the Molden file cannot be read (line " + std::to_string(L.at) + ").");
                file_number.push_back(static_cast<int>(number));
                std::string label(f[0]);
                std::string_view symbol = f[0];
                while (!symbol.empty() && !((symbol.back() >= 'a' && symbol.back() <= 'z') || (symbol.back() >= 'A' && symbol.back() <= 'Z')))
                    symbol.remove_suffix(1);
                // Z may be the charge left by a pseudopotential; then the symbol tells the element
                const int by_name = atomic_number(symbol);
                Atom a;
                a.Z = Z >= 0 && Z <= kElements ? static_cast<int>(Z) : 0;
                if (by_name && a.Z != by_name && a.Z != 0) {
                    a.Z = by_name;
                    d.core_charges.resize(d.atoms.size());
                    for (std::size_t i = 0; i < d.atoms.size(); ++i)
                        if (d.core_charges[i] == 0) d.core_charges[i] = d.atoms[i].Z;
                    d.core_charges.push_back(static_cast<double>(Z));
                } else if (!d.core_charges.empty()) {
                    d.core_charges.push_back(a.Z);
                }
                if (label != element_symbol(a.Z)) a.label = label;
                d.atoms.push_back(a);
                d.positions.push_back(Vec3{x, y, z} * unit);
            }
        } else if (name == "[core]" || name == "[pseudo]" || name == "[nval]") {
            // the core electrons a pseudopotential replaces: "atom : electrons"; [Nval]: "symbol valence charge"
            has_core = has_core || name != "[nval]";
            while (in_section()) {
                const std::string s = replace_all(std::string(L.next()), ":", " ");
                const auto f = fields(s);
                long a, c;
                if (d.core_charges.empty())
                    for (const Atom& x : d.atoms) d.core_charges.push_back(x.Z);
                if (name == "[nval]" && f.size() >= 2 && to_integer(f[1], c)) {
                    for (std::size_t i = 0; i < d.atoms.size(); ++i)
                        if (d.atoms[i].Z == atomic_number(f[0])) d.core_charges[i] = static_cast<double>(c);
                } else if (f.size() >= 2 && to_integer(f[f.size() - 2], a) && to_integer(f[f.size() - 1], c)) {
                    for (std::size_t i = 0; i < file_number.size(); ++i)
                        if (file_number[i] == a) d.core_charges[i] = name == "[core]" ? d.atoms[i].Z - static_cast<double>(c) : static_cast<double>(c);
                }
            }
        } else if (name == "[gto]") {
            const double unit = contains(option, "ang") ? kBohrInAngstrom * kBohrInAngstrom : 1.0;   // exponents in Å⁻²
            int atom = -1;
            while (in_section()) {
                const auto f = fields(L.next());
                if (f.empty()) continue;
                long number;
                if (to_integer(f[0], number)) {
                    const auto it = std::find(file_number.begin(), file_number.end(), static_cast<int>(number));
                    if (it == file_number.end()) throw ReadError("The basis set of the Molden file refers to an atom that does not exist.");
                    atom = static_cast<int>(it - file_number.begin());
                    continue;
                }
                const std::string kind = lower(f[0]);
                const bool sp = kind == "sp" || kind == "l";
                const int l = sp ? 0 : angular_momentum(kind);
                long n;
                if (l < 0 || atom < 0 || f.size() < 2 || !to_integer(f[1], n) || n < 1 || n > 1000)
                    throw ReadError(l < 0 && kind.size() == 1 ? "The basis set has “" + kind + "” functions, which ΨView does not support."
                                                              : "The basis set of the Molden file cannot be read (line " + std::to_string(L.at) + ").");
                double scale = 1;
                if (f.size() >= 3 && to_number(f[2], scale) && scale <= 0) scale = 1;
                RawShell s, p;
                s.atom = p.atom = atom;
                s.l = l;
                p.l = 1;
                for (long k = 0; k < n; ++k) {
                    const auto v = fields(L.next());
                    double a, c, c2 = 0;
                    if (v.size() < (sp ? 3u : 2u) || !to_number(v[0], a) || !to_number(v[1], c) || (sp && !to_number(v[2], c2)) || !(a > 0))
                        throw ReadError("The basis set of the Molden file cannot be read (line " + std::to_string(L.at) + ").");
                    s.exponents.push_back(a * scale * scale * unit);
                    s.coefficients.push_back(c);
                    p.exponents.push_back(a * scale * scale * unit);
                    p.coefficients.push_back(c2);
                }
                shells.push_back(s);
                if (sp) shells.push_back(p);
            }
        } else if (name == "[5d]" || name == "[5d7f]") {
            pure_d = pure_f = true;
        } else if (name == "[5d10f]") {
            pure_d = true;
            pure_f = false;
        } else if (name == "[7f]") {
            pure_f = true;
        } else if (name == "[9g]") {
            pure_g = true;
        } else if (name == "[11h]") {
            pure_h = true;
        } else if (name == "[sto]") {
            throw ReadError("The Molden file has Slater functions; ΨView draws orbitals of Gaussian functions.");
        } else if (name == "[mo]") {
            bool numbers_seen = true;
            while (in_section()) {
                const std::string_view s = trim(L.next());
                if (s.empty()) continue;
                const auto eq = s.find('=');
                if (eq != std::string_view::npos) {
                    if (numbers_seen) orbitals.emplace_back();
                    numbers_seen = false;
                    RawOrbital& o = orbitals.back();
                    const std::string key = lower(trim(s.substr(0, eq)));
                    const std::string_view value = trim(s.substr(eq + 1));
                    double x;
                    if (key == "sym") o.info.symmetry = std::string(value);
                    else if (key == "ene" && to_number(value, x)) o.info.energy = x;
                    else if (key == "occup" && to_number(value, x)) o.info.occupation = x;
                    else if (key == "spin") o.beta = starts_with(lower(value), "beta");
                    continue;
                }
                const auto f = fields(s);
                long k;
                double c;
                if (f.size() < 2 || !to_integer(f[0], k) || !to_number(f[1], c) || k < 1)
                    throw ReadError("The orbitals of the Molden file cannot be read (line " + std::to_string(L.at) + ").");
                if (orbitals.empty()) orbitals.emplace_back();
                numbers_seen = true;
                orbitals.back().c.emplace_back(static_cast<int>(k) - 1, c);
            }
        } else if (name == "[geometries]") {
            while (in_section()) {
                const auto f = fields(L.current());
                long n;
                if (f.empty()) {
                    L.next();
                    continue;
                }
                if (f.size() != 1 || !to_integer(f[0], n) || n < 1 || static_cast<std::size_t>(n) > L.count()) break;
                L.next();
                L.next();   // the comment
                Frame g;
                for (long i = 0; i < n && in_section(); ++i) {
                    const auto v = fields(L.next());
                    double x, y, z;
                    if (v.size() < 4 || !to_number(v[1], x) || !to_number(v[2], y) || !to_number(v[3], z)) break;
                    g.positions.push_back(Vec3{x, y, z} * kToBohr);
                    if (d.atoms.size() < static_cast<std::size_t>(n) && frames.empty()) {
                        d.atoms.push_back({atomic_number(v[0]), {}, kNone});
                        d.positions.push_back(g.positions.back());
                    }
                }
                if (g.positions.size() == static_cast<std::size_t>(n)) frames.push_back(g);
            }
        } else if (name == "[geoconv]") {
            bool reading = false;
            while (in_section()) {
                const auto f = fields(L.next());
                double x;
                if (f.size() == 1 && to_number(f[0], x)) {
                    if (reading) energies.push_back(x);
                } else {
                    reading = !f.empty() && lower(f[0]) == "energy";
                }
            }
        } else if (name == "[freq]" || name == "[int]") {
            auto& list = name == "[freq]" ? frequencies : intensities;
            while (in_section()) {
                const auto f = fields(L.next());
                double x;
                if (!f.empty() && to_number(f[0], x)) list.push_back(x);
            }
        } else if (name == "[fr-coord]") {
            while (in_section()) {
                const auto f = fields(L.next());
                double x, y, z;
                if (f.size() < 4 || !to_number(f[1], x) || !to_number(f[2], y) || !to_number(f[3], z)) continue;
                mode_geometry.push_back({x, y, z});   // always in bohr
                if (d.atoms.size() < mode_geometry.size()) {
                    std::string_view s = f[0];
                    while (!s.empty() && s.back() >= '0' && s.back() <= '9') s.remove_suffix(1);
                    d.atoms.push_back({atomic_number(s), {}, kNone});
                    d.positions.push_back(mode_geometry.back());
                }
            }
        } else if (name == "[fr-norm-coord]") {
            while (in_section()) {
                const auto f = fields(L.next());
                double x, y, z;
                if (!f.empty() && starts_with(lower(f[0]), "vib")) modes.emplace_back();
                else if (f.size() >= 3 && !modes.empty() && to_number(f[0], x) && to_number(f[1], y) && to_number(f[2], z))
                    modes.back().push_back({x, y, z});
            }
        }
    }
    if (d.atoms.empty()) throw ReadError("The Molden file contains no atoms.");
    d.title = title;
    const std::string origin = lower(all_titles);
    static const std::pair<const char*, const char*> programs[] = {
        {"orca", "ORCA"}, {"psi4", "Psi4"}, {"turbomole", "Turbomole"}, {"molpro", "Molpro"}, {"cfour", "CFOUR"},
        {"pyscf", "PySCF"}, {"xtb", "xTB"}, {"molcas", "OpenMolcas"}, {"dalton", "Dalton"}, {"nwchem", "NWChem"},
        {"q-chem", "Q-Chem"}, {"terachem", "TeraChem"}, {"mrcc", "MRCC"}, {"psilab", "ΨLab"}};
    for (const auto& [key, program] : programs)
        if (contains(origin, key)) {
            d.program = program;
            if (contains(lower(d.title), key)) d.title.clear();   // no name of a molecule
            break;
        }

    // ---- the basis and the orbitals
    int functions = 0;
    const auto pure = [&](int l) { return l == 2 ? pure_d : (l == 3 ? pure_f : (l == 4 ? pure_g : (l >= 5 ? pure_h || pure_g : false))); };
    for (const RawShell& s : shells) functions += pure(s.l) ? 2 * s.l + 1 : cartesian_size(s.l);
    if (!orbitals.empty() && !shells.empty()) {
        int highest = 0;
        for (const RawOrbital& o : orbitals)
            for (const auto& [k, c] : o.c) highest = std::max(highest, k + 1);
        if (highest > functions) {
            // [5D] and the like are left out by some programs
            const auto count = [&](bool all) {
                int n = 0;
                for (const RawShell& s : shells) n += all ? 2 * s.l + 1 : cartesian_size(s.l);
                return n;
            };
            if (count(false) == highest) pure_d = pure_f = pure_g = pure_h = false;
            else if (count(true) == highest) pure_d = pure_f = pure_g = pure_h = true;
            else throw ReadError("The orbitals of the Molden file do not match its basis set.");
            functions = highest;
        }
        // Every dialect gives a basis and coefficients; the right one makes the orbitals orthonormal.
        const auto build = [&](const Dialect& t, BasisSet& basis, std::vector<std::vector<double>>& out, std::size_t limit) {
            basis = {};
            std::vector<int> place;
            std::vector<double> factor;
            for (const RawShell& s : shells) {
                Shell n;
                n.l = s.l;
                n.atom = s.atom;
                n.centre = d.positions[static_cast<std::size_t>(s.atom)];
                n.exponents = s.exponents;
                n.pure = s.l >= 2 ? pure(s.l) : s.l == 0;
                n.coefficients = s.coefficients;
                if (t.primitives != Dialect::raw) {
                    n.coefficients = normalized_coefficients(s.l, s.exponents, s.coefficients, t.contraction);
                    if (t.primitives == Dialect::turbomole && !t.contraction)
                        for (double& c : n.coefficients) c *= std::sqrt(double_factorial(s.l));
                } else if (t.contraction) {
                    // the norm of the contraction with the coefficients as they are
                    std::vector<double> c = s.coefficients;
                    const std::vector<double> unit = normalized_coefficients(s.l, s.exponents, std::vector<double>(c.size(), 1.0), false);
                    for (std::size_t k = 0; k < c.size(); ++k) c[k] /= unit[k];
                    n.coefficients = normalized_coefficients(s.l, s.exponents, c, true);
                } else if (n.pure && s.l >= 2) {
                    // ORCA's primitives have the norm of the function xy (d), xyz (f), xxyz (g)
                    static const double f[] = {1, 1, 1, 1, 3, 3, 9};
                    for (double& c : n.coefficients) c *= std::sqrt(1.0 / f[s.l]);
                }
                const FunctionOrder o = molden_order(s.l, n.pure);
                for (std::size_t k = 0; k < o.place.size(); ++k) {
                    double f = 1;
                    if (!n.pure && s.l >= 2 && t.cartesian != Dialect::each) {
                        const double g = shell_transform(s.l, false).rows[static_cast<std::size_t>(o.place[k])][0].second;
                        f = t.cartesian == Dialect::inverse ? g
                            : t.cartesian == Dialect::as_xl ? 1 / g
                                                            : std::sqrt(double_factorial(s.l)) / g;
                    }
                    if (n.pure && t.orca_signs && s.l >= 3) {
                        const int m = std::abs(o.place[k] - s.l);
                        if (m == 3 || m == 4) f = -f;
                    }
                    place.push_back(basis.size + o.place[k]);
                    factor.push_back(f);
                }
                basis.add(n);
            }
            out.clear();
            for (const RawOrbital& o : orbitals) {
                if (out.size() == limit) break;
                std::vector<double> c(static_cast<std::size_t>(basis.size), 0.0);
                for (const auto& [k, v] : o.c)
                    c[static_cast<std::size_t>(place[static_cast<std::size_t>(k)])] = v * factor[static_cast<std::size_t>(k)];
                out.push_back(std::move(c));
            }
        };
        std::vector<Dialect> dialects = {
            {"standard", Dialect::normalised, false, Dialect::each, false},
            {"normalised contractions", Dialect::normalised, true, Dialect::each, false},
            {"ORCA", Dialect::raw, false, Dialect::each, true},
            {"ORCA, normalised", Dialect::raw, true, Dialect::each, true},
            {"CFOUR", Dialect::normalised, false, Dialect::as_product, false},
            {"CFOUR, normalised contractions", Dialect::normalised, true, Dialect::as_product, false},
            {"Turbomole", Dialect::turbomole, false, Dialect::each, false},
            {"norm of x^l", Dialect::normalised, false, Dialect::as_xl, false},
            {"norm of x^l, normalised contractions", Dialect::normalised, true, Dialect::as_xl, false},
            {"inverse norm", Dialect::normalised, false, Dialect::inverse, false},
            {"inverse norm, normalised contractions", Dialect::normalised, true, Dialect::inverse, false},
            {"normalised contractions, ORCA signs", Dialect::normalised, true, Dialect::each, true},
            {"raw primitives", Dialect::raw, false, Dialect::each, false},
            {"raw primitives, normalised contractions", Dialect::raw, true, Dialect::each, false}};
        // ORCA's signs do not show in the norm of an atom: its files are tried as its own first
        if (d.program == "ORCA") std::rotate(dialects.begin(), dialects.begin() + 2, dialects.begin() + 4);
        double best = 1e300;
        std::size_t chosen = 0;
        for (std::size_t k = 0; k < dialects.size() && best > 2e-3; ++k) {
            BasisSet basis;
            std::vector<std::vector<double>> c;
            build(dialects[k], basis, c, 40);
            // the two spins are orthonormal each on their own
            std::vector<std::vector<double>> a, b;
            for (std::size_t i = 0; i < c.size(); ++i) (orbitals[i].beta ? b : a).push_back(std::move(c[i]));
            const double e = std::max(orthonormality_error(basis, a), b.empty() ? 0.0 : orthonormality_error(basis, b));
            if (e < 0.5 * best) {
                best = e;
                chosen = k;
            }
        }
        std::vector<std::vector<double>> c;
        build(dialects[chosen], d.orbitals.basis, c, orbitals.size());
        if (best > 0.02)
            d.warnings.push_back(format("The orbitals of this file are not orthonormal in its basis set (deviation %.2g): the program that "
                                        "wrote it may use another convention, and the orbitals may be drawn wrongly.", best));
        OrbitalSet alpha, beta;
        bool any_beta = false, energies_given = false, fractional = false;
        for (const RawOrbital& o : orbitals) {
            any_beta = any_beta || o.beta;
            energies_given = energies_given || (has(o.info.energy) && o.info.energy != 0);
            fractional = fractional || std::fabs(o.info.occupation - std::round(o.info.occupation)) > 1e-4;
        }
        for (std::size_t i = 0; i < orbitals.size(); ++i) {
            OrbitalSet& s = orbitals[i].beta ? beta : alpha;
            Orbital info = orbitals[i].info;
            info.number = static_cast<int>(s.orbitals.size()) + 1;
            if (!energies_given) info.energy = kNone;
            s.orbitals.push_back(info);
            s.coefficients.push_back(std::move(c[i]));
        }
        alpha.natural = beta.natural = !energies_given || (fractional && !any_beta);
        if (any_beta) {
            alpha.title = "Alpha orbitals";
            beta.title = "Beta orbitals";
            alpha.spin = OrbitalSet::Spin::alpha;
            beta.spin = OrbitalSet::Spin::beta;
        } else {
            alpha.title = alpha.natural ? "Natural orbitals" : "Molecular orbitals";
        }
        if (!alpha.orbitals.empty()) d.orbitals.sets.push_back(std::move(alpha));
        if (!beta.orbitals.empty()) d.orbitals.sets.push_back(std::move(beta));
    }

    // ---- geometries and normal modes
    std::size_t skipped = 0;
    std::vector<Frame> good;
    for (Frame& f : frames) {
        if (f.positions.size() == d.atoms.size()) good.push_back(std::move(f));
        else ++skipped;
    }
    if (skipped) d.warnings.push_back(std::to_string(skipped) + (skipped == 1 ? " geometry" : " geometries") + " of the file with another number of atoms " + (skipped == 1 ? "is" : "are") + " not shown.");
    if (good.size() > 1) {
        Sequence s;
        s.kind = energies.size() >= good.size() ? Sequence::Kind::optimisation : Sequence::Kind::trajectory;
        s.title = s.kind == Sequence::Kind::optimisation ? "Geometry optimisation" : "Geometries";
        for (std::size_t k = 0; k < good.size(); ++k) {
            good[k].label = "Step " + std::to_string(k + 1) + " of " + std::to_string(good.size());
            if (energies.size() == good.size()) good[k].energy = energies[k];
        }
        s.frames = std::move(good);
        d.sequences.push_back(std::move(s));
    }
    if (!modes.empty() && modes.size() <= frequencies.size()) {
        if (mode_geometry.size() != d.atoms.size()) mode_geometry = d.positions;
        d.vibrations.equilibrium = mode_geometry;
        for (std::size_t k = 0; k < modes.size(); ++k) {
            if (modes[k].size() != d.atoms.size()) throw ReadError("The normal modes of the Molden file do not match its atoms.");
            NormalMode m;
            m.wavenumber = frequencies[k];
            if (intensities.size() == frequencies.size()) m.ir_intensity = intensities[k];
            m.displacement = modes[k];
            d.vibrations.modes.push_back(std::move(m));
        }
    }
    return d;
}

}  // namespace psiview
