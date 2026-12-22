// Output files of Gaussian and ORCA: the geometries, energies and normal modes (the orbitals are in the fchk
// and Molden files these programs write).
#include <algorithm>
#include <cmath>

#include "psiview/chemistry.h"
#include "psiview/elements.h"
#include "psiview/readers.h"
#include "psiview/text.h"

namespace psiview {

namespace {

constexpr double kToBohr = 1.0 / kBohrInAngstrom;

// The geometries of the file as the molecule and, if there are several, a sequence.
void use_frames(Document& d, std::vector<std::vector<int>> Z, std::vector<Frame> frames, bool optimisation) {
    if (frames.empty()) throw ReadError("The output file contains no geometry.");
    // the last molecule of the file (a file may hold several jobs)
    const std::vector<int>& last = Z.back();
    std::vector<Frame> kept;
    for (std::size_t k = 0; k < frames.size(); ++k) {
        if (Z[k] != last) continue;
        // the same geometry again (a new job at the end of an optimisation)
        if (!kept.empty()) {
            double largest = 0;
            for (std::size_t i = 0; i < last.size(); ++i) largest = std::max(largest, distance(frames[k].positions[i], kept.back().positions[i]));
            if (largest < 1e-5) {
                if (has(frames[k].energy)) kept.back().energy = frames[k].energy;
                continue;
            }
        }
        kept.push_back(std::move(frames[k]));
    }
    for (int z : last) d.atoms.push_back({z, {}, kNone});
    d.positions = kept.back().positions;
    if (kept.size() < 2) return;
    for (std::size_t k = 0; k < kept.size(); ++k) kept[k].label = "Step " + std::to_string(k + 1) + " of " + std::to_string(kept.size());
    Sequence s;
    s.kind = optimisation ? Sequence::Kind::optimisation : Sequence::Kind::trajectory;
    s.title = optimisation ? "Geometry optimisation" : "Geometries";
    align_sequence(kept, d.atoms, d.positions);
    s.frames = std::move(kept);
    d.sequences.push_back(std::move(s));
}

}  // namespace

Document read_gaussian_log(const std::string& text) {
    Document d;
    d.format = "Gaussian output";
    d.program = "Gaussian";
    Lines L(text);
    struct Geometries {
        std::vector<std::vector<int>> Z;
        std::vector<Frame> frames;
    } standard, input;
    Geometries* current = nullptr;
    std::vector<NormalMode> modes;
    std::vector<Vec3> mode_geometry;
    bool optimisation = false;
    std::string route;
    while (!L.end()) {
        const std::string_view s = L.next();
        if (s.size() < 6) continue;
        if (contains(s, "Standard orientation:") || contains(s, "Input orientation:") || contains(s, "Z-Matrix orientation:")) {
            Geometries& o = contains(s, "Standard") ? standard : input;
            for (int k = 0; k < 4; ++k) L.next();
            Frame f;
            std::vector<int> Z;
            while (!L.end() && !contains(L.current(), "-----")) {
                std::vector<double> v;
                if (!numbers(L.next(), v) || v.size() < 6) break;
                Z.push_back(v[1] >= 0 && v[1] <= kElements ? static_cast<int>(v[1]) : 0);
                f.positions.push_back(Vec3{v[v.size() - 3], v[v.size() - 2], v[v.size() - 1]} * kToBohr);
            }
            if (f.positions.empty()) continue;
            o.frames.push_back(std::move(f));
            o.Z.push_back(std::move(Z));
            current = &o;
        } else if (contains(s, "SCF Done:")) {
            const auto eq = s.find('=');
            const auto f = eq == std::string_view::npos ? std::vector<std::string_view>{} : fields(s.substr(eq + 1));
            double e;
            if (!f.empty() && to_number(f[0], e)) {
                if (!standard.frames.empty()) standard.frames.back().energy = e;
                if (!input.frames.empty()) input.frames.back().energy = e;
            }
        } else if (starts_with(trim(s), "#") && route.empty()) {
            route = std::string(trim(s));
            while (!L.end() && !contains(L.current(), "-----")) route += trim(L.next());
        } else if (contains(s, "Multiplicity =") && contains(s, "Charge =")) {
            const std::string t = replace_all(std::string(s), "=", " ");
            const auto f = fields(t);
            long q, m;
            for (std::size_t k = 0; k + 3 < f.size() && !d.has_charge; ++k)
                if (f[k] == "Charge" && to_integer(f[k + 1], q) && to_integer(f[k + 3], m)) {
                    d.charge = static_cast<int>(q);
                    d.multiplicity = static_cast<int>(std::max(1L, m));
                    d.has_charge = true;
                }
        } else if (contains(s, "GradGradGrad") || contains(s, "Berny optimization")) {
            optimisation = true;
        } else if (contains(s, "Harmonic frequencies (cm**-1)")) {
            modes.clear();   // the last analysis of the file
            if (current) mode_geometry = current->frames.back().positions;
        } else if (starts_with(trim(s), "Frequencies --")) {
            const auto after = [](std::string_view line) { return fields(line.substr(line.find("--") + 2)); };
            const auto f = after(s);
            const std::size_t first = modes.size();
            const auto symmetries = fields(L[L.at - 2]);
            for (std::size_t k = 0; k < f.size(); ++k) {
                NormalMode m;
                to_number(f[k], m.wavenumber);
                if (symmetries.size() == f.size() && symmetries[k] != "A" && symmetries[k] != "?A") m.symmetry = std::string(symmetries[k]);
                modes.push_back(std::move(m));
            }
            while (!L.end() && !starts_with(trim(L.current()), "Atom") && !starts_with(trim(L.current()), "Coord")) {
                const std::string_view line = L.next();
                if (!contains(line, "--")) continue;
                const auto v = after(line);
                for (std::size_t k = 0; k < std::min(v.size(), f.size()); ++k) {
                    double x;
                    if (!to_number(v[k], x)) continue;
                    if (contains(line, "Red. masses")) modes[first + k].reduced_mass = x;
                    if (contains(line, "Frc consts")) modes[first + k].force_constant = x;
                    if (contains(line, "IR Inten")) modes[first + k].ir_intensity = x;
                }
            }
            if (starts_with(trim(L.current()), "Coord")) {   // HPModes: the usual table follows later
                modes.resize(first);
                continue;
            }
            L.next();
            while (!L.end()) {
                std::vector<double> v;
                if (!numbers(L.current(), v) || v.size() != 2 + 3 * f.size()) break;
                L.next();
                for (std::size_t k = 0; k < f.size(); ++k) modes[first + k].displacement.push_back({v[2 + 3 * k], v[3 + 3 * k], v[4 + 3 * k]});
            }
        }
    }
    for (const auto f : fields(route))
        if (contains(f, "/") && !contains(f, "=")) d.level = std::string(f);
    // the coordinates of the normal modes are those of the standard orientation, where there is one
    Geometries& o = standard.frames.empty() ? input : standard;
    use_frames(d, std::move(o.Z), std::move(o.frames), optimisation);
    if (!modes.empty() && mode_geometry.size() == d.atoms.size()) {
        d.vibrations.equilibrium = mode_geometry;
        for (NormalMode& m : modes)
            if (m.displacement.size() == d.atoms.size()) d.vibrations.modes.push_back(std::move(m));
    }
    return d;
}

Document read_orca_output(const std::string& text) {
    Document d;
    d.format = "ORCA output";
    d.program = "ORCA";
    Lines L(text);
    std::vector<std::vector<int>> Z;
    std::vector<Frame> frames;
    std::vector<double> frequencies;
    std::vector<std::vector<double>> matrix;   // [coordinate][mode]
    std::vector<std::pair<int, double>> intensities;
    std::vector<Vec3> mode_geometry;
    bool optimisation = false;
    while (!L.end()) {
        const std::string_view s = trim(L.next());
        if (s == "CARTESIAN COORDINATES (ANGSTROEM)") {
            L.next();
            Frame f;
            std::vector<int> z;
            while (!L.end() && !blank(L.current())) {
                const auto v = fields(L.next());
                double x, y, w;
                if (v.size() < 4 || !to_number(v[v.size() - 3], x) || !to_number(v[v.size() - 2], y) || !to_number(v[v.size() - 1], w)) break;
                z.push_back(atomic_number(v[0]));
                f.positions.push_back(Vec3{x, y, w} * kToBohr);
            }
            if (f.positions.empty()) continue;
            frames.push_back(std::move(f));
            Z.push_back(std::move(z));
        } else if (starts_with(s, "FINAL SINGLE POINT ENERGY")) {
            const auto f = fields(s);
            double e;
            if (!frames.empty() && f.size() >= 5 && to_number(f[4], e)) frames.back().energy = e;
        } else if (contains(s, "GEOMETRY OPTIMIZATION CYCLE")) {
            optimisation = true;
        } else if (starts_with(s, "Total Charge") || starts_with(s, "Multiplicity")) {
            const auto f = fields(s);
            long n;
            if (to_integer(f.back(), n)) {
                (s[0] == 'T' ? d.charge : d.multiplicity) = static_cast<int>(s[0] == 'T' ? n : std::max(1L, n));
                d.has_charge = true;
            }
        } else if (starts_with(s, "|") && contains(s, "> !") && d.level.empty()) {
            const auto f = fields(s.substr(s.find("> !") + 3));
            if (f.size() >= 2) d.level = std::string(f[0]) + "/" + std::string(f[1]);
        } else if (s == "VIBRATIONAL FREQUENCIES") {
            frequencies.clear();
            matrix.clear();
            intensities.clear();
            if (!frames.empty()) mode_geometry = frames.back().positions;
            while (!L.end()) {
                const std::string_view t = trim(L.current());
                if (t == "NORMAL MODES" || t == "IR SPECTRUM") break;
                L.next();
                const auto f = fields(t);
                double x;
                if (f.size() >= 3 && f[0].back() == ':' && f[2] == "cm**-1" && to_number(f[1], x)) frequencies.push_back(x);
            }
        } else if (s == "NORMAL MODES") {
            const std::size_t n = frequencies.size();
            matrix.assign(n, std::vector<double>(n, 0.0));
            while (!L.end() && trim(L.current()) != "IR SPECTRUM" && !starts_with(trim(L.current()), "RAMAN")) {
                // blocks of columns: a line of mode numbers, then a line for every coordinate
                const auto head = fields(L.next());
                std::vector<long> columns;
                for (const auto h : head) {
                    long c;
                    if (!to_integer(h, c) || c < 0 || static_cast<std::size_t>(c) >= n) {
                        columns.clear();
                        break;
                    }
                    columns.push_back(c);
                }
                if (columns.empty()) continue;
                for (std::size_t row = 0; row < n && !L.end(); ++row) {
                    std::vector<double> v;
                    if (!numbers(L.current(), v) || v.size() != columns.size() + 1) break;
                    L.next();
                    for (std::size_t k = 0; k < columns.size(); ++k) matrix[row][static_cast<std::size_t>(columns[k])] = v[k + 1];
                }
            }
            if (!L.end() && trim(L.current()) == "IR SPECTRUM") continue;
        } else if (s == "IR SPECTRUM") {
            // "Mode freq eps Int T**2 ..." (ORCA 5) or "Mode freq T**2 TX TY TZ" (ORCA 4), both in km/mol
            std::size_t column = 2;
            for (int k = 0; k < 6 && !L.end(); ++k) {
                const std::string_view h = L.next();
                if (!contains(h, "Mode")) continue;
                if (contains(h, "Int")) column = 3;
                break;
            }
            while (!L.end()) {
                const auto f = fields(L.next());
                if (f.empty()) {
                    if (!intensities.empty()) break;
                    continue;
                }
                long k;
                double x;
                if (f[0].back() == ':' && to_integer(f[0].substr(0, f[0].size() - 1), k) && f.size() > column && to_number(f[column], x))
                    intensities.emplace_back(static_cast<int>(k), x);
                else if (!intensities.empty()) break;
            }
        }
    }
    use_frames(d, std::move(Z), std::move(frames), optimisation);
    const std::size_t n = 3 * d.atoms.size();
    if (matrix.size() == n && mode_geometry.size() == d.atoms.size()) {
        d.vibrations.equilibrium = mode_geometry;
        for (std::size_t k = 0; k < n; ++k) {
            if (std::fabs(frequencies[k]) < 1e-6) continue;   // translations and rotations
            NormalMode m;
            m.wavenumber = frequencies[k];
            for (std::size_t i = 0; i < d.atoms.size(); ++i) m.displacement.push_back({matrix[3 * i][k], matrix[3 * i + 1][k], matrix[3 * i + 2][k]});
            for (const auto& [mode, x] : intensities)
                if (mode == static_cast<int>(k)) m.ir_intensity = x;
            d.vibrations.modes.push_back(std::move(m));
        }
    }
    return d;
}

}  // namespace psiview
