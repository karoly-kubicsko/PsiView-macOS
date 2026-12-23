// Gaussian cube files: orbitals, densities, potentials on a grid.
#include <algorithm>
#include <cmath>

#include "psiview/elements.h"
#include "psiview/readers.h"
#include "psiview/text.h"

namespace psiview {

Document read_cube(const std::string& text) {
    Document d;
    d.format = "Cube";
    Lines L(text);
    const std::string first(trim(L.next())), second(trim(L.next()));
    d.title = first;
    std::vector<double> v;
    const auto fail = [&](const char* what) { return ReadError("The cube file cannot be read: " + std::string(what) + " (line " + std::to_string(L.at) + ")."); };
    if (!numbers(L.next(), v) || v.size() < 4) throw fail("expected the number of atoms and the origin");
    const bool several = v[0] < 0;               // a list of orbitals follows the atoms
    if (std::fabs(v[0]) > 1e6 || v[0] != std::floor(v[0])) throw fail("expected the number of atoms");
    const long atoms = std::labs(static_cast<long>(v[0]));
    long per_point = v.size() >= 5 ? std::max(1L, static_cast<long>(v[4])) : 1;
    const Vec3 origin{v[1], v[2], v[3]};
    long n[3];
    Vec3 axis[3];
    double unit = 1;
    for (int k = 0; k < 3; ++k) {
        if (!numbers(L.next(), v) || v.size() < 4 || std::fabs(v[0]) < 1 || std::fabs(v[0]) > 100000) throw fail("expected an axis of the grid");
        n[k] = std::labs(static_cast<long>(v[0]));
        if (v[0] < 0) unit = 1 / kBohrInAngstrom;   // a negative number of points: lengths in Å
        axis[k] = {v[1], v[2], v[3]};
    }
    for (long i = 0; i < atoms; ++i) {
        if (!numbers(L.next(), v) || v.size() < 5) throw fail("expected an atom");
        Atom a;
        a.Z = v[0] >= 0 && v[0] <= kElements ? static_cast<int>(v[0]) : 0;
        d.atoms.push_back(a);
        d.positions.push_back(Vec3{v[2], v[3], v[4]} * unit);
        d.core_charges.push_back(v[1] > 0 ? v[1] : a.Z);
    }
    std::vector<long> numbers_of;
    if (several) {
        v.clear();
        if (!read_numbers(L, 1, v)) {
            // the number of orbitals and their numbers on one line
            --L.at;
            const auto f = fields(L.current());
            long m;
            if (f.empty() || !to_integer(f[0], m) || m < 1 || m > 100000) throw fail("expected the numbers of the orbitals");
            v.clear();
            if (!read_numbers(L, static_cast<std::size_t>(m) + 1, v)) throw fail("expected the numbers of the orbitals");
        } else if (v[0] >= 1) {
            const std::size_t m = static_cast<std::size_t>(v[0]);
            if (m > 100000 || !read_numbers(L, m, v)) throw fail("expected the numbers of the orbitals");
        }
        for (std::size_t k = 1; k < v.size(); ++k) numbers_of.push_back(static_cast<long>(v[k]));
        per_point = static_cast<long>(numbers_of.size());
        if (per_point < 1) throw fail("expected the numbers of the orbitals");
    }
    const double points = static_cast<double>(n[0]) * static_cast<double>(n[1]) * static_cast<double>(n[2]);
    if (points * static_cast<double>(per_point) > static_cast<double>(text.size())) throw ReadError("The cube file is incomplete: it has fewer values than its grid needs.");
    Grid g;
    g.origin = origin * unit;
    // the last axis runs fastest in the file
    for (std::size_t k = 0; k < 3; ++k) {
        g.axes[k] = axis[2 - k] * unit;
        g.n[k] = static_cast<int>(n[2 - k]);
    }
    if (!(g.cell() > 1e-12)) throw ReadError("The axes of the grid are not independent.");
    const std::size_t size = g.size(), count = static_cast<std::size_t>(per_point);
    std::vector<std::shared_ptr<Volume>> volumes;
    for (std::size_t k = 0; k < count; ++k) {
        auto x = std::make_shared<Volume>();
        x->grid = g;
        x->values.reserve(size);
        volumes.push_back(x);
    }
    std::size_t read = 0;
    const std::size_t total = size * count;
    while (read < total && !L.end()) {
        for (const auto f : fields(L.next())) {
            if (read == total) break;
            double x;
            if (!to_number(f, x)) {
                const std::string s = lower(f);
                if (contains(s, "nan") || contains(s, "inf") || contains(s, "*")) x = 0;
                else throw fail("expected a number");
            }
            volumes[read % count]->values.push_back(static_cast<float>(x));
            ++read;
        }
    }
    if (read < total) throw ReadError("The cube file is incomplete: it ends after " + std::to_string(read) + " of " + std::to_string(total) + " values.");
    const std::string about = lower(first + " " + second);
    for (std::size_t k = 0; k < count; ++k) {
        Volume& x = *volumes[k];
        const auto [lo, hi] = std::minmax_element(x.values.begin(), x.values.end());
        x.minimum = *lo;
        x.maximum = *hi;
        // small negative values (rounding, a pseudo-density) do not make a density signed
        x.is_signed = x.minimum < -1e-3 * std::max(x.maximum, 1e-30);
        if (several) {
            x.kind = Volume::Kind::orbital;
            x.title = "Orbital " + std::to_string(numbers_of[k]);
            x.is_signed = true;
        } else {
            const bool potential = contains(about, "potential") || contains_word(about, "esp");
            const bool density = contains(about, "density") || contains_word(about, "rho");
            const bool spin = contains(about, "spin") || contains(about, "difference");
            const bool orbital = contains(about, "orbital") || contains_word(about, "mo") || contains_word(about, "homo") || contains_word(about, "lumo");
            x.kind = potential ? Volume::Kind::potential
                     : density && !spin && !x.is_signed ? Volume::Kind::density
                     : orbital || (x.is_signed && !density) ? Volume::Kind::orbital
                     : x.is_signed ? Volume::Kind::other : Volume::Kind::density;
            x.title = !second.empty() && !contains(lower(second), "outer") ? second : (first.empty() ? "Volume" : first);
            if (count > 1) x.title += " (" + std::to_string(k + 1) + ")";
        }
        d.volumes.push_back(volumes[k]);
    }
    return d;
}

}  // namespace psiview
