// Gaussian's formatted checkpoint files.
#include <algorithm>
#include <cmath>
#include <map>

#include "psiview/readers.h"
#include "psiview/text.h"

namespace psiview {

Document read_fchk(const std::string& text) {
    Document d;
    d.format = "Gaussian formatted checkpoint";
    d.program = "Gaussian";
    Lines L(text);
    d.title = std::string(trim(L.next()));
    {
        const auto f = fields(L.next());   // type of job, method, basis set
        if (f.size() >= 3) d.level = std::string(f[1]) + "/" + std::string(f[2]);
    }
    std::map<std::string, double> scalar;
    std::map<std::string, std::vector<double>> array;
    while (!L.end()) {
        const std::string_view s = L.next();
        // the name in columns 1-40, the type in 44, then the value or N= and the number of values
        if (s.size() < 45 || s[0] == ' ') continue;
        const char type = s[43];
        const std::string name(trim(s.substr(0, 43)));
        const std::string_view rest = trim(s.substr(44));
        if (starts_with(rest, "N=")) {
            long n = 0;
            if (!to_integer(trim(rest.substr(2)), n) || n < 0 || static_cast<std::size_t>(n) > text.size())
                throw ReadError("The entry “" + name + "” of the checkpoint file is damaged.");
            if (type != 'I' && type != 'R') continue;
            std::vector<double>& v = array[name];
            v.clear();
            if (!read_numbers(L, static_cast<std::size_t>(n), v)) {
                // "********" for a number too large for its field: the entry is left out
                array.erase(name);
                if (L.end()) d.warnings.push_back("The checkpoint file ends within the entry “" + name + "”.");
            }
        } else {
            double x;
            if ((type == 'I' || type == 'R') && to_number(rest, x)) scalar[name] = x;
        }
    }
    const auto get = [&](const char* name) -> const std::vector<double>& {
        static const std::vector<double> none;
        const auto it = array.find(name);
        return it == array.end() ? none : it->second;
    };
    const auto &Z = get("Atomic numbers"), &xyz = get("Current cartesian coordinates");
    if (Z.empty() || xyz.size() != 3 * Z.size()) throw ReadError("This is not a formatted checkpoint file: it has no atoms.");
    const auto &core = get("Nuclear charges"), &mulliken = get("Mulliken Charges");
    const std::size_t atoms = Z.size();
    for (std::size_t i = 0; i < atoms; ++i) {
        Atom a;
        a.Z = Z[i] > 0 && Z[i] < 119 ? static_cast<int>(Z[i]) : 0;
        if (core.size() == atoms && core[i] == 0) a.Z = 0;   // a ghost atom has the number of its element
        if (mulliken.size() == atoms) a.charge = mulliken[i];
        d.atoms.push_back(a);
        d.positions.push_back({xyz[3 * i], xyz[3 * i + 1], xyz[3 * i + 2]});
    }
    if (core.size() == atoms) d.core_charges = core;
    if (scalar.count("Charge") && scalar.count("Multiplicity")) {
        d.charge = static_cast<int>(scalar["Charge"]);
        d.multiplicity = std::max(1, static_cast<int>(scalar["Multiplicity"]));
        d.has_charge = true;
    }
    if (scalar.count("Total Energy")) d.properties.emplace_back("Energy", pretty(scalar["Total Energy"], 8) + " Eₕ");

    // ---- the basis: shell types 0 s, 1 p, -1 sp, 2 / -2 d (Cartesian / spherical), ...
    const auto &types = get("Shell types"), &counts = get("Number of primitives per shell"), &map = get("Shell to atom map"),
               &a = get("Primitive exponents"), &c = get("Contraction coefficients"), &cp = get("P(S=P) Contraction coefficients"),
               &centres = get("Coordinates of each shell");
    const auto &ca = get("Alpha MO coefficients"), &cb = get("Beta MO coefficients");
    if (!types.empty() && !ca.empty()) {
        if (counts.size() != types.size() || map.size() != types.size() || a.size() != c.size())
            throw ReadError("The basis set of the checkpoint file is damaged.");
        BasisSet& basis = d.orbitals.basis;
        std::vector<int> place;
        std::size_t p = 0;
        for (std::size_t s = 0; s < types.size(); ++s) {
            const int type = static_cast<int>(types[s]);
            const int l = type == -1 ? 1 : std::abs(type);
            const std::size_t n = static_cast<std::size_t>(std::max(0.0, counts[s]));
            const std::size_t atom = static_cast<std::size_t>(std::max(1.0, map[s])) - 1;
            if (l > kMaxL) throw ReadError("The basis set has functions with l = " + std::to_string(l) + ", which ΨView does not support.");
            if (p + n > a.size() || atom >= atoms) throw ReadError("The basis set of the checkpoint file is damaged.");
            Shell shell;
            shell.atom = static_cast<int>(atom);
            shell.centre = centres.size() == 3 * types.size() ? Vec3{centres[3 * s], centres[3 * s + 1], centres[3 * s + 2]} : d.positions[atom];
            shell.exponents.assign(a.begin() + static_cast<std::ptrdiff_t>(p), a.begin() + static_cast<std::ptrdiff_t>(p + n));
            const auto add = [&](int angular, bool pure, const std::vector<double>& source) {
                Shell x = shell;
                x.l = angular;
                x.pure = pure;
                const std::vector<double> raw(source.begin() + static_cast<std::ptrdiff_t>(p), source.begin() + static_cast<std::ptrdiff_t>(p + n));
                x.coefficients = normalized_coefficients(angular, x.exponents, raw);
                const FunctionOrder o = molden_order(angular, pure, true);
                for (int k : o.place) place.push_back(basis.size + k);
                basis.add(x);
            };
            if (type == -1) {
                if (cp.size() != a.size()) throw ReadError("The basis set of the checkpoint file is damaged.");
                add(0, true, c);
                add(1, false, cp);
            } else {
                add(l, l == 0 || type < -1, c);
            }
            p += n;
        }
        const std::size_t nbf = static_cast<std::size_t>(basis.size);
        const std::size_t na = static_cast<std::size_t>(std::max(0.0, scalar["Number of alpha electrons"]));
        const std::size_t nb = static_cast<std::size_t>(std::max(0.0, scalar["Number of beta electrons"]));
        const auto make = [&](const std::vector<double>& from, const std::vector<double>& energies, const char* title, OrbitalSet::Spin spin) {
            if (from.size() % nbf != 0) throw ReadError("The orbitals of the checkpoint file do not match its basis set.");
            OrbitalSet s;
            s.title = title;
            s.spin = spin;
            for (std::size_t k = 0; k < from.size() / nbf; ++k) {
                Orbital o;
                o.number = static_cast<int>(k) + 1;
                if (k < energies.size()) o.energy = energies[k];
                o.occupation = spin == OrbitalSet::Spin::beta ? (k < nb ? 1 : 0)
                               : spin == OrbitalSet::Spin::alpha ? (k < na ? 1 : 0)
                                                                 : (k < na ? 1 : 0) + (k < nb ? 1 : 0);
                s.orbitals.push_back(o);
                std::vector<double> v(nbf);
                for (std::size_t mu = 0; mu < nbf; ++mu) v[static_cast<std::size_t>(place[mu])] = from[k * nbf + mu];
                s.coefficients.push_back(std::move(v));
            }
            d.orbitals.sets.push_back(std::move(s));
        };
        if (cb.empty()) {
            make(ca, get("Alpha Orbital Energies"), "Molecular orbitals", OrbitalSet::Spin::both);
        } else {
            make(ca, get("Alpha Orbital Energies"), "Alpha orbitals", OrbitalSet::Spin::alpha);
            make(cb, get("Beta Orbital Energies"), "Beta orbitals", OrbitalSet::Spin::beta);
        }
        for (const OrbitalSet& s : d.orbitals.sets) {
            const double e = orthonormality_error(basis, s.coefficients);
            if (e > 0.02) {
                d.warnings.push_back(format("The orbitals of this file are not orthonormal in its basis set (deviation %.2g).", e));
                break;
            }
        }
    }

    // ---- the geometries of an optimisation, a scan or a reaction path
    std::vector<Frame> frames;
    bool path = false;   // a reaction path (IRC)
    for (const char* kind : {"Opt point", "IRC point"})
        for (int point = 1; frames.empty() || kind[0] == 'O' || point > 1; ++point) {
            const std::string head = format("%s %7d ", kind, point);
            const auto g = array.find(head + "Geometries");
            if (g == array.end()) break;
            path = kind[0] == 'I';
            const auto r = array.find(head + "Results for each geome");
            const std::size_t n = g->second.size() / (3 * atoms);
            const std::size_t step = r != array.end() && n > 0 ? r->second.size() / n : 0;
            for (std::size_t k = 0; k < n; ++k) {
                Frame f;
                for (std::size_t i = 0; i < atoms; ++i)
                    f.positions.push_back({g->second[3 * (k * atoms + i)], g->second[3 * (k * atoms + i) + 1], g->second[3 * (k * atoms + i) + 2]});
                if (step) f.energy = r->second[k * step];
                // of a scan only the last step of every point
                if (point > 1 || array.count(format("%s %7d ", kind, 2) + "Geometries")) {
                    if (k + 1 < n) continue;
                    f.label = "Point " + std::to_string(point);
                }
                frames.push_back(std::move(f));
            }
        }
    if (frames.size() > 1) {
        const bool scan = !frames[0].label.empty();
        Sequence s;
        s.kind = scan ? Sequence::Kind::scan : (path ? Sequence::Kind::trajectory : Sequence::Kind::optimisation);
        s.title = path ? "Reaction path" : (scan ? "Scan" : "Geometry optimisation");
        for (std::size_t k = 0; k < frames.size(); ++k)
            frames[k].label = (scan || path ? "Point " : "Step ") + std::to_string(k + 1) + " of " + std::to_string(frames.size());
        s.frames = std::move(frames);
        d.sequences.push_back(std::move(s));
    }

    // ---- normal modes (Freq=SaveNormalModes)
    const auto &e2 = get("Vib-E2"), &mode = get("Vib-Modes");
    if (!mode.empty() && !e2.empty()) {
        const std::size_t n = mode.size() / (3 * atoms);
        if (n * 3 * atoms == mode.size() && e2.size() >= 4 * n) {
            d.vibrations.equilibrium = d.positions;
            for (std::size_t k = 0; k < n; ++k) {
                NormalMode m;
                m.wavenumber = e2[k];
                m.reduced_mass = e2[n + k];
                m.force_constant = e2[2 * n + k];
                m.ir_intensity = e2[3 * n + k];
                for (std::size_t i = 0; i < atoms; ++i)
                    m.displacement.push_back({mode[3 * (k * atoms + i)], mode[3 * (k * atoms + i) + 1], mode[3 * (k * atoms + i) + 2]});
                d.vibrations.modes.push_back(std::move(m));
            }
        }
    }
    return d;
}

}  // namespace psiview
