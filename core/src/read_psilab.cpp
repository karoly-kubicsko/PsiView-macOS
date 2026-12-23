// The results of ΨLab: output files with their archive section, and JSON exports.
#include <nlohmann/json.hpp>

#include "psiview/chemistry.h"
#include "psiview/readers.h"
#include "psiview/text.h"

namespace psiview {

namespace {

using nlohmann::json;

// Values that may be missing or null
const json* find(const json& j, const char* key) {
    if (!j.is_object()) return nullptr;
    const auto it = j.find(key);
    return it == j.end() || it->is_null() ? nullptr : &*it;
}
double number(const json& j, const char* key, double fallback = kNone) {
    const json* v = find(j, key);
    return v && v->is_number() ? v->get<double>() : fallback;
}
std::string string(const json& j, const char* key) {
    const json* v = find(j, key);
    return v && v->is_string() ? v->get<std::string>() : std::string{};
}
bool flag(const json& j, const char* key) {
    const json* v = find(j, key);
    return v && v->is_boolean() && v->get<bool>();
}

struct Geometry {
    std::vector<Atom> atoms;
    std::vector<Vec3> positions;
};

Geometry geometry(const json& list) {
    Geometry g;
    for (const json& a : list) {
        Atom x;
        x.Z = a.at("Z").get<int>();
        const json& p = a.at("position");
        g.positions.push_back({p.at(0).get<double>(), p.at(1).get<double>(), p.at(2).get<double>()});
        g.atoms.push_back(x);
    }
    return g;
}

bool same(const std::vector<Atom>& a, const std::vector<Atom>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].Z != b[i].Z) return false;
    return true;
}

std::string method_title(const std::string& m) {
    if (m == "FCI") return "Full-CI";
    if (m == "RHF") return "HF";
    return m;
}

// The JSON between the markers of the (last) archive; empty without a complete one.
std::string archive_of(const std::string& text) {
    const std::size_t begin = text.rfind("@@PSILAB-ARCHIVE-BEGIN");
    if (begin == std::string::npos) return {};
    const std::size_t end = text.find("@@PSILAB-ARCHIVE-END", begin);
    if (end == std::string::npos) return {};
    const Lines lines(std::string_view(text).substr(begin, end - begin));
    std::string out;
    out.reserve(end - begin);
    for (std::size_t i = 1; i < lines.count(); ++i) out += lines[i];
    return out;
}

}  // namespace

Document read_psilab(const std::string& text) {
    Document d;
    const std::string_view content = trim(text);
    const bool is_json = !content.empty() && content.front() == '{';
    d.format = is_json ? "ΨLab results (JSON)" : "ΨLab output";
    const std::string body = is_json ? std::string(content) : archive_of(text);
    if (body.empty())
        throw ReadError("This output file has no archive of its results. Output files of ΨLab 13.0 and later end with one; it holds "
                        "the geometries and the orbitals.");
    json j;
    try {
        j = json::parse(body);
    } catch (const json::exception&) {
        throw ReadError("The results in this file are damaged: they are not valid JSON.");
    }
    if (const json* a = find(j, "archive")) {
        d.program = string(*a, "program");
        if (string(*a, "kind") == "nuclear-motion")
            throw ReadError("This is a nuclear-motion calculation of ΨLab: it has energy levels, but no molecule or orbitals to show in 3D.");
    }
    if (d.program.empty()) d.program = "ΨLab";
    if (find(j, "isotopologue") && find(j, "levels") && !find(j, "orbitals"))
        throw ReadError("This is a nuclear-motion calculation of ΨLab: it has energy levels, but no molecule or orbitals to show in 3D.");
    try {
        const json* input = find(j, "input");
        const json* molecule = find(j, "molecule");
        const json* orbitals = find(j, "orbitals");
        Geometry g;
        if (orbitals && find(*orbitals, "atoms")) g = geometry(orbitals->at("atoms"));
        else if (molecule && find(*molecule, "atoms")) g = geometry(molecule->at("atoms"));
        else throw ReadError(string(j, "error").empty() ? "The file contains no molecule." : "ΨLab reports: " + string(j, "error"));
        d.atoms = g.atoms;
        d.positions = g.positions;

        // ---- what was calculated
        std::string method, basis;
        if (input) {
            method = method_title(string(*input, "method"));
            basis = string(*input, "basis");
        }
        const bool szabo_ostlund = !molecule && find(j, "hf");
        if (szabo_ostlund) {
            d.title = "HeH⁺";
            d.charge = 1;
            d.has_charge = true;
            d.level = "HF/STO-" + (input ? std::to_string(static_cast<int>(number(*input, "nGaussians", 3))) : std::string("n")) + "G";
        } else {
            const std::string title = molecule ? string(*molecule, "title") : "";
            const std::string name = molecule ? string(*molecule, "name") : "";
            const std::string formula = molecule ? string(*molecule, "formula") : "";
            if (molecule) {
                d.charge = static_cast<int>(number(*molecule, "charge", 0));
                d.multiplicity = static_cast<int>(number(*molecule, "multiplicity", 1));
                d.has_charge = true;
            }
            if (!title.empty()) d.title = plain_title(title);
            else if (!name.empty() && name != "custom") d.title = name == "HeH+" ? "HeH⁺" : unicode_formula(name);
            else if (!formula.empty()) d.title = unicode_formula(formula);
            if (!method.empty()) d.level = method + "/" + basis;
            if (const json* sp = find(j, "singlePoint")) {
                const json* job = find(j, "job");
                std::string b = job ? string(*job, "singlePointBasis") : "";
                d.level = method_title(string(*sp, "method")) + "/" + (b.empty() ? basis : b) + "//" + d.level;
            }
        }
        const auto energy = [](double e) { return pretty(e, 8) + " Eₕ"; };
        if (const json* job = find(j, "job")) {
            const std::string t = string(*job, "title");
            if (!t.empty()) d.properties.emplace_back("Job", t);
            if (has(number(*job, "finalEnergy"))) d.properties.emplace_back("Energy", energy(number(*job, "finalEnergy")));
        } else if (const json* hf = find(j, "hf")) {
            d.properties.emplace_back("Energy", energy(number(*hf, "totalEnergy")));
        }
        if (const json* r = find(j, "rhf")) {
            const std::string reference = string(*r, "reference");
            if (!reference.empty()) d.properties.emplace_back("Reference", reference);
            if (reference == "UHF") d.properties.emplace_back("⟨S²⟩", pretty(number(*r, "S2", 0), 4) + " (exact " + pretty(number(*r, "S2Exact", 0), 2) + ")");
        }
        for (const char* key : {"error", "refusal"})
            if (const std::string e = string(j, key); !e.empty() && (d.warnings.empty() || d.warnings.back() != "ΨLab: " + e))
                d.warnings.push_back("ΨLab: " + e);

        // ---- geometries
        const auto add = [&](Sequence s, bool& skipped) {
            if (s.frames.size() < 2 || skipped) return;
            align_sequence(s.frames, d.atoms, d.positions);
            d.sequences.push_back(std::move(s));
        };
        if (const json* o = find(j, "optimization")) {
            Sequence s;
            const bool ts = flag(*o, "transitionState");
            s.kind = ts ? Sequence::Kind::transition_state : Sequence::Kind::optimisation;
            s.title = ts ? "Transition-state search" : "Geometry optimisation";
            bool wrong = false;
            const json& steps = o->at("history");
            for (const json& step : steps) {
                Geometry h = geometry(step.at("geometry").at("atoms"));
                wrong = wrong || !same(h.atoms, d.atoms);
                Frame f;
                f.positions = std::move(h.positions);
                f.energy = number(step, "energy");
                f.label = "Step " + std::to_string(static_cast<int>(number(step, "step", static_cast<double>(s.frames.size() + 1)))) + " of " + std::to_string(steps.size());
                s.frames.push_back(std::move(f));
            }
            add(std::move(s), wrong);
        }
        if (const json* o = find(j, "scan")) {
            Sequence s;
            s.kind = Sequence::Kind::scan;
            s.title = "Relaxed scan";
            const json& c = o->at("coordinate");
            s.parameter = string(c, "definition");
            const bool degrees = string(c, "unit") == "degrees";
            s.unit = degrees ? "°" : " Å";
            bool wrong = false;
            for (const json& point : o->at("points")) {
                Geometry h = geometry(point.at("geometry").at("atoms"));
                wrong = wrong || !same(h.atoms, d.atoms);
                Frame f;
                f.positions = std::move(h.positions);
                f.energy = number(point, "energy");
                f.parameter = number(point, "value");
                f.label = s.parameter + " = " + pretty(f.parameter, degrees ? 1 : 4) + s.unit;
                s.frames.push_back(std::move(f));
            }
            add(std::move(s), wrong);
        }
        if (const json* f = find(j, "frequencies")) {
            const Geometry h = geometry(f->at("geometry").at("atoms"));
            if (same(h.atoms, d.atoms)) {
                d.vibrations.equilibrium = h.positions;
                for (const json& m : f->at("modes")) {
                    NormalMode n;
                    n.wavenumber = number(m, "wavenumber", 0);
                    if (flag(m, "imaginary") && n.wavenumber > 0) n.wavenumber = -n.wavenumber;
                    n.symmetry = string(m, "symmetry");
                    n.reduced_mass = number(m, "reducedMass");
                    n.force_constant = number(m, "forceConstant");
                    n.ir_intensity = number(m, "irIntensity");
                    for (const json& r : m.at("displacement"))
                        n.displacement.push_back({r.at(0).get<double>(), r.at(1).get<double>(), r.at(2).get<double>()});
                    if (n.displacement.size() == d.atoms.size()) d.vibrations.modes.push_back(std::move(n));
                }
            }
            if (const std::string p = string(*f, "pointGroup"); !p.empty()) d.properties.emplace_back("Point group", unicode_formula(p));
            if (const json* mu = find(*f, "dipole"); mu && mu->is_array() && mu->size() == 3) {
                // atomic units -> debye
                const double x = mu->at(0).get<double>(), y = mu->at(1).get<double>(), z = mu->at(2).get<double>();
                d.properties.emplace_back("Dipole moment", pretty(2.541746473 * std::sqrt(x * x + y * y + z * z), 3) + " D");
            }
        }

        // ---- orbitals
        if (orbitals) {
            BasisSet& b = d.orbitals.basis;
            b.name = string(*orbitals, "basis");
            b.size = orbitals->at("functions").get<int>();
            if (b.size < 1 || b.size > 1000000) throw ReadError("The basis set in the file is damaged.");
            for (const json& s : orbitals->at("shells")) {
                Shell x;
                x.l = s.at("l").get<int>();
                if (x.l < 0 || x.l > kMaxL) throw ReadError("The basis set has functions with l = " + std::to_string(x.l) + ", which ΨView does not support.");
                x.atom = static_cast<int>(number(s, "atom", -1));
                const json& c = s.at("center");
                x.centre = {c.at(0).get<double>(), c.at(1).get<double>(), c.at(2).get<double>()};
                x.exponents = s.at("exponents").get<std::vector<double>>();
                x.coefficients = s.at("coefficients").get<std::vector<double>>();
                x.first = s.at("first").get<int>();
                x.pure = !find(s, "pure") || flag(s, "pure");   // files of ΨLab 13.0: spherical functions only
                if (x.exponents.size() != x.coefficients.size() || x.first < 0 || x.first + x.size() > b.size)
                    throw ReadError("The basis set in the file is damaged.");
                b.shells.push_back(std::move(x));
            }
            d.core_charges.clear();
            const json& atoms = orbitals->at("atoms");
            for (std::size_t i = 0; i < d.atoms.size(); ++i) {
                const json* ecp = find(atoms.at(i), "ecp");
                d.core_charges.push_back(d.atoms[i].Z - (ecp ? number(*ecp, "core", 0) : 0));
            }
            for (const json& s : orbitals->at("sets")) {
                OrbitalSet set;
                set.title = replace_all(string(s, "title"), "Full CI", "Full-CI");   // as ΨLab wrote it up to 27.0
                set.note = string(s, "note");
                set.natural = string(s, "kind") == "natural";
                const std::string spin = string(s, "spin");
                set.spin = spin == "alpha" ? OrbitalSet::Spin::alpha : (spin == "beta" ? OrbitalSet::Spin::beta : OrbitalSet::Spin::both);
                for (const json& o : s.at("orbitals")) {
                    Orbital x;
                    x.number = static_cast<int>(number(o, "number", static_cast<double>(set.orbitals.size() + 1)));
                    x.energy = number(o, "energy");
                    x.occupation = number(o, "occupation", 0);
                    x.label = replace_all(string(o, "label"), "-", "\xE2\x88\x92");
                    set.orbitals.push_back(std::move(x));
                }
                for (const json& c : s.at("coefficients")) {
                    set.coefficients.push_back(c.get<std::vector<double>>());
                    if (set.coefficients.back().size() != static_cast<std::size_t>(b.size)) throw ReadError("The orbitals in the file do not match the basis set.");
                }
                if (set.coefficients.size() != set.orbitals.size()) throw ReadError("The orbitals in the file are damaged.");
                d.orbitals.sets.push_back(std::move(set));
            }
        }
    } catch (const json::exception& e) {
        throw ReadError("The results in this file cannot be read; it may come from another version of ΨLab.");
    }
    return d;
}

}  // namespace psiview
