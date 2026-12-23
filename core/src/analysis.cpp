#include "psiview/analysis.h"

#include <cmath>
#include <stdexcept>

#include "psiview/potential.h"
#include "psiview/text.h"

namespace psiview {

namespace {

inline std::size_t idx(int i) { return static_cast<std::size_t>(i); }

// The orbitals and occupations that make the density: of one set, or (-1) of the canonical sets.
bool occupied(const Document& d, int set, std::vector<const std::vector<double>*>& orbitals, std::vector<double>& weights, bool spin) {
    bool any = false;
    for (std::size_t s = 0; s < d.orbitals.sets.size(); ++s) {
        const OrbitalSet& o = d.orbitals.sets[s];
        if (set >= 0 ? s != idx(set) : o.natural) continue;
        if (!o.complete || o.coefficients.size() != o.orbitals.size()) return false;
        for (std::size_t k = 0; k < o.orbitals.size(); ++k) {
            double w = o.orbitals[k].occupation;
            if (spin) {
                if (o.spin == OrbitalSet::Spin::beta) w = -w;
                // restricted open shell: the singly occupied orbitals
                else if (o.spin == OrbitalSet::Spin::both) w = std::fabs(w - 1) < 0.01 ? 1 : 0;
            }
            if (std::fabs(w) < 1e-8) continue;
            orbitals.push_back(&o.coefficients[k]);
            weights.push_back(w);
            any = true;
        }
    }
    return any;
}

double two_digits(double x) {
    if (!(x > 0)) return x;
    const double p = std::pow(10.0, std::floor(std::log10(x)) - 1);
    return std::round(x / p) * p;
}

}  // namespace

std::vector<DerivedField> derived_fields(const Document& d) {
    std::vector<DerivedField> out;
    if (d.orbitals.basis.empty()) return out;
    std::vector<const std::vector<double>*> c;
    std::vector<double> w;
    bool canonical = false;
    for (const OrbitalSet& s : d.orbitals.sets) canonical = canonical || !s.natural;
    if (canonical && occupied(d, -1, c, w, false)) {
        out.push_back({{FieldKind::density, -1, 0}, "Electron density"});
        c.clear();
        w.clear();
        if (occupied(d, -1, c, w, true)) out.push_back({{FieldKind::spin, -1, 0}, "Spin density"});
        out.push_back({{FieldKind::potential, -1, 0}, "Electrostatic potential"});
    }
    for (std::size_t s = 0; s < d.orbitals.sets.size(); ++s) {
        if (!d.orbitals.sets[s].natural) continue;
        c.clear();
        w.clear();
        const int k = static_cast<int>(s);
        if (occupied(d, k, c, w, false)) {
            const std::string of = contains(d.orbitals.sets[s].title, "Full-CI") ? " (Full-CI)" : (canonical ? " (natural orbitals)" : "");
            out.push_back({{FieldKind::density, k, 0}, "Electron density" + of});
            if (!canonical) out.push_back({{FieldKind::potential, k, 0}, "Electrostatic potential"});
        }
    }
    return out;
}

std::unique_ptr<Field> make_field(const Document& d, const FieldChoice& c) {
    switch (c.kind) {
        case FieldKind::orbital: {
            if (c.a < 0 || idx(c.a) >= d.orbitals.sets.size()) throw std::invalid_argument("no such orbital set");
            const OrbitalSet& s = d.orbitals.sets[idx(c.a)];
            if (c.b < 0 || idx(c.b) >= s.orbitals.size()) throw std::invalid_argument("no such orbital");
            if (!s.hydrogenic.empty()) {
                const auto& q = s.hydrogenic[idx(c.b)];
                return std::make_unique<HydrogenicField>(q.n, q.l, q.m, d.orbitals.nuclear_charge);
            }
            return std::make_unique<OrbitalField>(d.orbitals.basis, s.coefficients.at(idx(c.b)));
        }
        case FieldKind::density:
        case FieldKind::spin: {
            std::vector<const std::vector<double>*> o;
            std::vector<double> w;
            if (!occupied(d, c.a, o, w, c.kind == FieldKind::spin)) throw std::invalid_argument("the file does not have every occupied orbital: the density cannot be formed");
            auto f = std::make_unique<DensityField>(d.orbitals.basis, o, w);
            if (c.kind == FieldKind::spin) f->is_signed = true;   // also where only alpha orbitals add to it
            return f;
        }
        case FieldKind::potential: {
            std::vector<const std::vector<double>*> o;
            std::vector<double> w, z;
            if (!occupied(d, c.a, o, w, false)) throw std::invalid_argument("the file does not have every occupied orbital: the potential cannot be formed");
            for (std::size_t i = 0; i < d.atoms.size(); ++i) z.push_back(d.nuclear_charge(i));
            return std::make_unique<PotentialField>(d.orbitals.basis, density_matrix(d.orbitals.basis.size, o, w), d.positions, z);
        }
        case FieldKind::volume:
            if (c.a < 0 || idx(c.a) >= d.volumes.size()) throw std::invalid_argument("no such volume");
            return std::make_unique<VolumeField>(d.volumes[idx(c.a)]);
    }
    throw std::invalid_argument("no such field");
}

std::string field_title(const Document& d, const FieldChoice& c) {
    if (c.kind == FieldKind::volume) return c.a >= 0 && idx(c.a) < d.volumes.size() ? d.volumes[idx(c.a)]->title : std::string{};
    if (c.kind == FieldKind::orbital) {
        if (c.a < 0 || idx(c.a) >= d.orbitals.sets.size() || c.b < 0 || idx(c.b) >= d.orbitals.sets[idx(c.a)].orbitals.size()) return {};
        const OrbitalSet& s = d.orbitals.sets[idx(c.a)];
        const Orbital& o = s.orbitals[idx(c.b)];
        if (!s.hydrogenic.empty()) return o.label;
        std::string t = (s.spin == OrbitalSet::Spin::alpha ? "α orbital " : (s.spin == OrbitalSet::Spin::beta ? "β orbital " : (s.natural ? "Natural orbital " : "Orbital "))) + std::to_string(o.number);
        if (!o.label.empty()) t += " (" + o.label + ")";
        return t;
    }
    for (const DerivedField& f : derived_fields(d))
        if (f.choice == c) return f.title;
    return {};
}

SampledField::SampledField(std::shared_ptr<const Document> d, const FieldChoice& c, const Task* task)
    : document(std::move(d)), choice(c), field(make_field(*document, c)), survey(*field, task) {}

double SampledField::default_level() const {
    const double largest = survey.largest();
    if (!(largest > 0)) return 0.05;
    const auto usual = [&](double level, double least_share, double otherwise) {
        const double share = survey.enclosed(level);
        // at least a good part of it inside, and well below its largest value
        if (level < 0.6 * largest && !(share < least_share)) return level;
        const double by_share = survey.level_for(otherwise);
        return two_digits(has(by_share) && by_share > 0 ? std::min(by_share, 0.6 * largest) : 0.3 * largest);
    };
    switch (choice.kind) {
        case FieldKind::orbital: return document->orbitals.sets[idx(choice.a)].hydrogenic.empty() ? usual(0.05, 0.35, 0.7) : usual(1e9, 0, 0.7);
        case FieldKind::density: return usual(0.002, 0.3, 0.9);
        case FieldKind::spin: return usual(0.005, 0.3, 0.8);
        case FieldKind::potential: return 0.05;
        case FieldKind::volume:
            switch (document->volumes[idx(choice.a)]->kind) {
                case Volume::Kind::orbital: return usual(0.05, 0.35, 0.7);
                case Volume::Kind::density: return usual(0.002, 0.3, 0.9);
                case Volume::Kind::potential: return std::min(0.05, two_digits(0.4 * largest));
                default: return usual(1e9, 0, 0.6);
            }
    }
    return 0.05;
}

std::string surface_note(const SampledField& drawn, const FieldChoice& shown, double level, const Surface* surface) {
    const Document& d = *drawn.document;
    std::string s = field_title(d, shown);
    if (shown.kind == FieldKind::orbital) {
        const OrbitalSet& set = d.orbitals.sets.at(idx(shown.a));
        const Orbital& o = set.orbitals.at(idx(shown.b));
        if (has(o.energy)) s += ", ε = " + pretty(o.energy, 5) + " Eₕ";
        if (set.natural) s += ", occupation " + pretty(o.occupation, 5);
    }
    s += ".";
    const double share = drawn.survey.enclosed(level);
    if (surface && surface->positive.empty() && surface->negative.empty()) {
        s += " Nothing reaches this isovalue; the largest value is " + format("%.3g", drawn.survey.largest()) + ".";
    } else if (has(share)) {
        std::string whole = drawn.field->measure == Field::Measure::square ? "its density" : "the electrons";
        if (drawn.choice.kind == FieldKind::spin) whole = "the spin density";
        if (drawn.choice.kind == FieldKind::volume && drawn.field->measure == Field::Measure::linear) whole = "the values in the file";
        s += " The surface encloses " + pretty(100 * share, share > 0.99 ? 1 : 0) + " % of " + whole + ".";
    }
    if (surface && surface->cut) s += " It is open where the volume in the file ends.";
    return s;
}

}  // namespace psiview
