// What a file contains: the molecule, the sequences of geometries, the normal modes, the orbitals and
// the volumes. Every reader fills a Document; everything the viewer shows comes from one.
#pragma once

#include <cstddef>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "psiview/basis.h"
#include "psiview/grid.h"
#include "psiview/math.h"

namespace psiview {

constexpr double kNone = std::numeric_limits<double>::quiet_NaN();
inline bool has(double x) { return !std::isnan(x); }

struct Atom {
    int Z = 0;                // 0: a dummy or ghost atom
    std::string label;        // the name in the file ("CA", "C12"); empty: the element symbol
    double charge = kNone;    // partial charge (e), if the file gives one
};

struct Bond {
    int a = 0, b = 0;
    int order = 1;            // 1, 2, 3; 4: aromatic
};
inline bool operator==(const Bond& p, const Bond& q) { return p.a == q.a && p.b == q.b && p.order == q.order; }

// One geometry of a sequence.
struct Frame {
    std::vector<Vec3> positions;   // bohr
    std::string label;             // "Step 3 of 7", "D = 120.0°"
    double energy = kNone;         // E_h
    double parameter = kNone;      // of a scan (Å or degrees)
};

// The steps of an optimisation, the points of a scan, the frames of a trajectory.
struct Sequence {
    enum class Kind { optimisation, transition_state, scan, trajectory };
    Kind kind = Kind::trajectory;
    std::string title;             // "Geometry optimisation"
    std::string parameter;         // "D(H3–O1–O2–H4)" ("" unless a scan)
    std::string unit;              // "°" or "Å"
    std::vector<Frame> frames;
};

struct NormalMode {
    double wavenumber = 0;         // cm⁻¹; negative: imaginary
    std::string symmetry;
    double reduced_mass = kNone;   // u
    double force_constant = kNone; // mdyn/Å
    double ir_intensity = kNone;   // km/mol
    std::vector<Vec3> displacement;
    bool imaginary() const { return wavenumber < 0; }
};

struct Vibrations {
    std::vector<Vec3> equilibrium;  // bohr, in the orientation of the displacements
    std::vector<NormalMode> modes;
};

struct Orbital {
    int number = 0;                // from 1, in its set
    double energy = kNone;         // E_h
    double occupation = 0;         // electrons
    std::string label;             // "HOMO", "LUMO+1"
    std::string symmetry;          // "a1", "1 B2u"
};

struct OrbitalSet {
    std::string title;             // "RHF canonical orbitals", "Alpha orbitals"
    std::string note;              // a remark of the program
    enum class Spin { both, alpha, beta };
    Spin spin = Spin::both;
    bool natural = false;          // natural orbitals: occupations instead of energies
    bool complete = true;          // every occupied orbital is in the set (the density can be formed)
    std::vector<Orbital> orbitals;
    // The coefficients of orbital k in the basis (Gaussian orbitals)
    std::vector<std::vector<double>> coefficients;
    // The quantum numbers of orbital k (hydrogen-like orbitals; empty otherwise)
    struct Hydrogenic { int n, l, m; };
    std::vector<Hydrogenic> hydrogenic;
};

// The orbitals of a calculation. All sets share one basis.
struct Orbitals {
    BasisSet basis;                // empty for hydrogen-like orbitals
    double nuclear_charge = 0;     // of hydrogen-like orbitals
    std::vector<OrbitalSet> sets;
    bool empty() const { return sets.empty(); }
};

// Values on a grid (cube files).
struct Volume {
    enum class Kind { orbital, density, potential, other };
    std::string title;
    Kind kind = Kind::other;
    bool is_signed = false;        // has values of both signs: drawn as ±c
    Grid grid;
    std::vector<float> values;     // in the order of Grid::index
    double minimum = 0, maximum = 0;
};

struct Document {
    std::string name;              // the file name
    std::string format;            // "ΨLab output", "Molden"
    std::string program;           // the program that wrote it, if it says so
    std::string title;             // plain text, e.g. "H₂O"
    std::string level;             // "CCSD/aug-cc-pVDZ"

    std::vector<Atom> atoms;
    std::vector<Vec3> positions;   // bohr: the geometry of the orbitals, else the final geometry
    std::vector<Bond> bonds;
    bool bonds_in_file = false;    // given by the file (otherwise found from the distances)
    int charge = 0, multiplicity = 1;
    bool has_charge = false;       // the file gives charge and multiplicity

    std::vector<Sequence> sequences;
    Vibrations vibrations;
    Orbitals orbitals;
    std::vector<std::shared_ptr<const Volume>> volumes;

    std::vector<std::pair<std::string, std::string>> properties;  // for the information panel
    std::vector<std::string> warnings;

    std::string symbol(std::size_t i) const;           // "C"; "X" for a dummy atom
    std::string atom_name(std::size_t i) const;        // "C12"
    std::string formula() const;                       // Hill order with Unicode subscripts, "C₆H₆"
    double nuclear_charge(std::size_t i) const;        // Z less the core electrons of a pseudopotential
    std::vector<double> core_charges;                  // the effective nuclear charges, if the file gives them
};

// "C6H6" -> "C₆H₆", and the LaTeX of ΨLab's titles: "CO$_2$" -> "CO₂", "NH$_4^+$" -> "NH₄⁺".
std::string unicode_formula(const std::string& text);
std::string plain_title(const std::string& latex);

}  // namespace psiview
