// The readers: small files of every format, their variants, and what is wrong with them.
#include "check.h"
#include "psiview/chemistry.h"
#include "psiview/readers.h"
#include "psiview/writers.h"

using namespace psiview;

namespace {

double angstrom(const Document& d, int i, int j) { return measure_distance(d.positions[static_cast<std::size_t>(i)], d.positions[static_cast<std::size_t>(j)]); }

}  // namespace

TEST(xyz) {
    const Document d = read_text("3\nwater, H$_2$O\nO 0 0 0.1173\nH 0 0.7572 -0.4692\n1 0 -0.7572 -0.4692\n", "water.xyz");
    CHECK_EQ(d.title, "water, H₂O");
    CHECK_EQ(d.atoms[2].Z, 1);
    CHECK_EQ(d.bonds.size(), 2u);
    CHECK_NEAR(angstrom(d, 0, 1), 0.95779, 1e-4);
    CHECK(d.sequences.empty());
}

TEST(xyz_trajectory) {
    std::string text;
    for (int k = 0; k < 4; ++k) text += "2\nstep " + std::to_string(k) + "  E = -1." + std::to_string(k) + "\nH 0 0 0\nH 0 0 0." + std::to_string(7 + k % 3) + "\n";
    const Document d = read_text(text + "\n\n", "h2.xyz");
    CHECK_EQ(d.sequences.size(), 1u);
    CHECK_EQ(d.sequences[0].frames.size(), 4u);
    CHECK_NEAR(d.sequences[0].frames[2].energy, -1.2, 1e-12);
    // the ways programs write energies
    const auto energy = [](const std::string& comment) {
        const std::string one = "1\n" + comment + "\nHe 0 0 0\n";
        return read_text(one + "1\n\nHe 0 0 1\n", "x.xyz").sequences.at(0).frames[0].energy;
    };
    CHECK_NEAR(energy("Coordinates from ORCA-job run E -76.026"), -76.026, 1e-12);
    CHECK_NEAR(energy("energy=-5.25 pbc=\"F F F\""), -5.25, 1e-12);
    CHECK_NEAR(energy(" SCF done E(RHF) = -2.85 "), -2.85, 1e-12);
    CHECK(!has(energy("frame 7 of 10")));
    // a damaged end: the frames before it are kept
    const Document cut = read_text(text + "2\nlast\nH 0 0 0\n", "h2.xyz");
    CHECK_EQ(cut.sequences[0].frames.size(), 4u);
    CHECK_EQ(cut.warnings.size(), 1u);
}

TEST(symbols_in_capitals) {
    const Document d = read_text("7\nx\nHG 0 0 0\nCD 4 0 0\nHO 8 0 0\nHF 12 0 0\nCE 16 0 0\nCL 20 0 0\nH1A 24 0 0\n", "x.xyz");
    const int Z[] = {80, 48, 67, 72, 58, 17, 1};
    for (std::size_t i = 0; i < 7; ++i) CHECK_EQ(d.atoms[i].Z, Z[i]);
}

TEST(extended_xyz) {
    const Document d = read_text("2\nLattice=\"5 0 0 0 5 0 0 0 5\" Properties=id:I:1:species:S:1:pos:R:3:forces:R:3 energy=-3.5\n1 C 0 0 0 9 9 9\n2 O 0 0 1.128 9 9 9\n", "co.xyz");
    CHECK_EQ(d.atoms[0].Z, 6);
    CHECK_NEAR(angstrom(d, 0, 1), 1.128, 1e-9);
    CHECK_EQ(d.title, "CO");
    CHECK_EQ(d.bonds[0].order, 3);
}

TEST(xyz_errors) {
    CHECK_THROWS(read_text("", "a.xyz"), ReadError, "empty");
    CHECK_THROWS(read_text("hello\n", "a.xyz"), ReadError, "number of atoms");
    CHECK_THROWS(read_text("3\nx\nH 0 0 0\n", "a.xyz"), ReadError, "ends after 1 of 3");
    CHECK_THROWS(read_text("1\nx\nQq 0 0 0\n", "a.xyz"), ReadError, "not an element");
    CHECK_THROWS(read_text("1\nx\nH 0 zero 0\n", "a.xyz"), ReadError, "line 3");
    CHECK_THROWS(read_text("999999999999\nx\nH 0 0 0\n", "a.xyz"), ReadError, "too many atoms");
    CHECK_THROWS(read_text("-4\nx\n", "a.xyz"), ReadError, "number of atoms");
}

TEST(gaussian_input) {
    const Document d = read_text("%chk=a.chk\n! a comment\n#p B3LYP/6-31G(d) Opt\n  Geom=Connectivity\n\nCarbon dioxide\n\n0 1\nC1 0.0 0.0 0.0\nO(Fragment=1) 0.0 0.0 1.16\nO -1 0.0 0.0 -1.16\n\n1 2 2.0 3 2.0\n2\n3\n\n", "co2.gjf");
    CHECK_EQ(d.title, "Carbon dioxide");
    CHECK_EQ(d.level, "b3lyp/6-31g(d)");
    CHECK_EQ(d.atoms.size(), 3u);
    CHECK(d.bonds_in_file);
    CHECK_EQ(d.bonds.size(), 2u);
    CHECK_EQ(d.bonds[0].order, 2);
    // whole numbers as coordinates; symbols in capitals
    const Document w = read_text("# HF/3-21G\n\nt\n\n0 1\nO 0 0 0\nH 0.0 0.757 0.587\nH 0 1 0\n\n", "x.gjf");
    CHECK_EQ(w.atoms.size(), 3u);
    CHECK_NEAR(angstrom(w, 0, 2), 1, 1e-12);
    const Document hg = read_text("# HF/LANL2DZ\n\nt\n\n0 1\nHG 0 0 0\nCL 0 0 2.3\nCL -1 0.0 0.0 -2.3\n\n", "x.gjf");
    CHECK_EQ(hg.atoms[0].Z, 80);
    CHECK_EQ(hg.atoms[2].Z, 17);
    CHECK_THROWS(read_text("# HF Geom=AllCheck\n\n", "x.com"), ReadError, "checkpoint");
    CHECK_THROWS(read_text("# HF/3-21G\n\nt\n\nH 0 0 0\n", "x.com"), ReadError, "charge");
}

TEST(z_matrix) {
    // hydrogen peroxide: the internal coordinates come out as they went in
    const Document d = read_text("# HF/6-31G\n\nperoxide\n\n0 1\nO\nO 1 roo\nH 1 roh 2 a\nH 2 roh 1 a 3 d\n\nroo=1.4556\nroh=0.967\na 102.32\nd 113.70\n\n", "h2o2.gjf");
    CHECK_EQ(d.atoms.size(), 4u);
    CHECK_NEAR(angstrom(d, 0, 1), 1.4556, 1e-9);
    CHECK_NEAR(angstrom(d, 1, 3), 0.967, 1e-9);
    CHECK_NEAR(measure_angle(d.positions[2], d.positions[0], d.positions[1]), 102.32, 1e-9);
    CHECK_NEAR(*measure_dihedral(d.positions[2], d.positions[0], d.positions[1], d.positions[3]), 113.70, 1e-9);
    // negated variables, names of atoms, a dummy atom
    const Document w = read_text("# HF/6-31G\n\nwater\n\n0 1\nX\nO1 X 1.0\nH2 O1 r X t\nH3 O1 r X t H2 -p\n\nr 0.96\nt 127.7\np 180.0\n\n", "w.gjf");
    CHECK_EQ(w.atoms[0].Z, 0);
    CHECK_NEAR(measure_angle(w.positions[2], w.positions[1], w.positions[3]), 104.6, 1e-6);
    // the values under headings, with and without a blank line before
    for (const char* gap : {"", "\n"}) {
        const Document v = read_text(std::string("# HF/6-31G\n\nt\n\n0 1\nO\nH 1 r\nH 1 r 2 a\n") + gap + "Variables:\nr 0.96\n" + gap + "Constants:\na 104.5\n\n", "v.gjf");
        CHECK_EQ(v.atoms.size(), 3u);
        CHECK_NEAR(measure_angle(v.positions[1], v.positions[0], v.positions[2]), 104.5, 1e-9);
    }
    CHECK_THROWS(read_text("# HF/6-31G\n\nt\n\n0 1\nO\nH 1 r\n\n", "x.gjf"), ReadError, "no value for the distance “r”");
    CHECK_THROWS(read_text("# HF/6-31G\n\nt\n\n0 1\nO\nH 5 1.0\n\n", "x.gjf"), ReadError, "not placed yet");
}

TEST(orca_input) {
    const Document d = read_text("! B3LYP def2-SVP\n* xyz -1 2\nO 0 0 0\nH 0 0 0.97\n*\n", "oh.inp");
    CHECK_EQ(d.charge, -1);
    CHECK_EQ(d.multiplicity, 2);
    CHECK_EQ(d.atoms.size(), 2u);
    const Document b = read_text("! HF def2-SVP\n! Bohrs TightSCF\n* xyz 0 1\nH 0 0 0\nH 0 0 1.4\n*\n", "h2.inp");
    CHECK_NEAR(b.positions[1].z, 1.4, 1e-12);
    CHECK_NEAR(read_text("! HF # not in Bohrs\n* xyz 0 1\nCD 0 0 0\nH 0 0 1\n*\n", "h.inp").positions[1].z, 1 / kBohrInAngstrom, 1e-12);
    CHECK_THROWS(read_text("molecule = H2O\nmethod = HF\n", "h2o.inp"), ReadError, "no coordinates");
}

TEST(pdb) {
    const Document d = read_text(
        "TITLE     TEST\n"
        "ATOM      1  N   ALA A   1      11.104   6.134  -6.504  1.00  0.00           N\n"
        "ATOM      2  CA AALA A   1      11.639   6.071  -5.147  1.00  0.00           C\n"
        "ATOM      3  CA BALA A   1      99.000   6.071  -5.147  1.00  0.00           C\n"
        "HETATM    4 CA    CA A   2      20.000   6.000  -5.000  1.00  0.00\n"
        "HETATM    5  C1  LIG A   3      30.000   6.000  -5.000\n"
        "HETATM    6  O1  LIG A   3      31.220   6.000  -5.000\n"
        "CONECT    5    6    6\nCONECT    6    5    5\nEND\n",
        "x.pdb");
    CHECK_EQ(d.title, "TEST");
    CHECK_EQ(d.atoms.size(), 5u);   // the second position of CA is left out
    CHECK_EQ(d.atoms[1].Z, 6);
    CHECK_EQ(d.atoms[2].Z, 20);      // calcium by its place in the name
    CHECK_EQ(d.bonds.size(), 2u);
    CHECK_EQ(d.bonds[1].order, 2);
    CHECK_THROWS(read_text("HEADER    NOTHING\nEND\n", "x.pdb"), ReadError, "no atoms");
}

TEST(mol_and_sdf) {
    const std::string v2000 =
        "ethene\n  test\n\n  6  5  0  0  0  0  0  0  0  0999 V2000\n"
        "    0.0000    0.0000    0.6700 C   0  0\n    0.0000    0.0000   -0.6700 C   0  0\n    0.0000    0.9300    1.2400 H   0  0\n"
        "    0.0000   -0.9300    1.2400 H   0  0\n    0.0000    0.9300   -1.2400 H   0  0\n    0.0000   -0.9300   -1.2400 H   0  0\n"
        "  1  2  2  0\n  1  3  1  0\n  1  4  1  0\n  2  5  1  0\n  2  6  1  0\nM  END\n";
    const Document d = read_text(v2000, "e.mol");
    CHECK_EQ(d.title, "ethene");
    CHECK_EQ(d.bonds.size(), 5u);
    CHECK_EQ(d.bonds[0].order, 2);
    const Document two = read_text(v2000 + "$$$$\n" + v2000 + "$$$$\n", "e.sdf");
    CHECK_EQ(two.sequences.at(0).frames.size(), 2u);
    CHECK_THROWS(read_text("a\nb\nc\nno counts\n", "e.mol"), ReadError, "numbers of atoms");
    CHECK_THROWS(read_text("a\n\n\n  1  1  0     V2000\n 0 0 0 C\n  1  7  1\nM  END\n", "e.mol"), ReadError, "do not exist");
}

TEST(mol2) {
    const Document d = read_text("@<TRIPOS>MOLECULE\nHCN\n3 2\nSMALL\n@<TRIPOS>ATOM\n1 H1 0 0 0 H 1 L 0.2\n2 C1 0 0 1.07 C.1 1 L -0.1\n3 N1 0 0 2.22 N.1 1 L -0.1\n@<TRIPOS>BOND\n1 1 2 1\n2 2 3 3\n", "h.mol2");
    CHECK_EQ(d.title, "HCN");
    CHECK_EQ(d.bonds[1].order, 3);
    CHECK_NEAR(d.atoms[0].charge, 0.2, 1e-12);
}

TEST(cube) {
    const std::string head = "title\nMO coefficients\n", grid = "    2    1.0 0 0\n    2    0 1.0 0\n    3    0 0 0.5\n    2    2.0  0.1 0.2 0.3\n";
    const Document d = read_text(head + "    1   0.0 0.0 0.0\n" + grid + "1 2 3 4 5 6\n-7 8 9\n10 11 12\n", "a.cube");
    const Volume& v = *d.volumes.at(0);
    CHECK_EQ(v.grid.n[0], 3);   // z runs fastest
    CHECK_NEAR(v.values[v.grid.index(2, 1, 0)], 6, 0);
    CHECK_NEAR(distance(v.grid.point(2, 1, 0), {0, 1, 1}), 0, 1e-12);
    CHECK_NEAR(v.values[v.grid.index(0, 0, 1)], -7, 0);
    CHECK(v.is_signed);
    // two orbitals in one file
    const Document two = read_text(head + "   -1   0.0 0.0 0.0\n" + grid + "    2    5    6\n1 -1 2 -2 3 -3 4 -4 5 -5 6 -6 7 -7 8 -8 9 -9 10 -10 11 -11 12 -12\n", "a.cube");
    CHECK_EQ(two.volumes.size(), 2u);
    CHECK_EQ(two.volumes[1]->title, "Orbital 6");
    CHECK_NEAR(two.volumes[1]->values[2], -3, 0);
    // lengths in Å when the numbers of points are negative
    const Document a = read_text("t\nd\n    1   0 0 0\n   -2    1.0 0 0\n   -2    0 1.0 0\n   -2    0 0 1.0\n    2    2.0  0 0 1.0\n1 2 3 4 5 6 7 8\n", "a.cube");
    CHECK_NEAR(length(a.volumes[0]->grid.axes[0]) * kBohrInAngstrom, 1, 1e-12);
    CHECK_THROWS(read_text(head + "    1   0.0 0.0 0.0\n" + grid + "1 2 3 4\n", "a.cube"), ReadError, "incomplete");
    CHECK_THROWS(read_text(head + "nonsense\n", "a.cube"), ReadError, "number of atoms");
    CHECK_THROWS(read_text(head + "    0   0 0 0\n 90000 1 0 0\n 90000 0 1 0\n 90000 0 0 1\n", "a.cube"), ReadError, "incomplete");
}

TEST(molden_dialects) {
    // The same d function of one electron as several programs write it: the orbital must have norm 1 every time
    const auto file = [](const std::string& title, double contraction, const std::string& mo) {
        return "[Molden Format]\n[Title]\n" + title + "\n[Atoms] AU\nC 1 6 0 0 0\n[GTO]\n1 0\nd 1 1.0\n0.8 " + std::to_string(contraction) + "\n\n[MO]\nSym= a\nEne= -0.5\nSpin= Alpha\nOccup= 2.0\n" + mo;
    };
    const auto norm_error = [](const Document& d) { return orthonormality_error(d.orbitals.basis, d.orbitals.sets.at(0).coefficients); };
    CHECK_NEAR(norm_error(read_text(file("standard", 1, " 4 1.0\n"), "a.molden")), 0, 1e-6);                                  // xy
    CHECK_NEAR(norm_error(read_text(file("standard", 1, " 1 0.86602540\n 2 -0.86602540\n"), "a.molden")), 0, 1e-6);       // x² - y²
    CHECK_NEAR(norm_error(read_text(file("Turbomole", 1, " 4 0.57735027\n"), "a.molden")), 0, 1e-6);
    // CFOUR: xy has norm 1, x² and y² have sqrt(3)
    CHECK_NEAR(norm_error(read_text(file("CFOUR", 1, " 1 0.5\n 2 -0.5\n"), "a.molden")), 0, 1e-6);
    // no convention fits: a warning, but the file opens
    const Document odd = read_text(file("odd", 1, " 4 7.0\n"), "a.molden");
    CHECK_EQ(odd.warnings.size(), 1u);
    CHECK(odd.warnings[0].find("not orthonormal") != std::string::npos);
}

TEST(molden_sections) {
    const Document d = read_text(
        "[Molden Format]\n[FREQ]\n 1595.0\n-120.5\n[FR-COORD]\nO 0 0 0.2217\nH 0 1.4309 -0.8867\nH 0 -1.4309 -0.8867\n[FR-NORM-COORD]\nvibration 1\n0 0 0.07\n0 -0.4 -0.5\n0 0.4 -0.5\n"
        "vibration 2\n0 0 0\n1 0 0\n-1 0 0\n[INT]\n67.0\n0.0\n[GEOMETRIES] XYZ\n3\n\nO 0 0 0\nH 0 1 0\nH 0 0 1\n3\n\nO 0 0 0\nH 0 0.96 0\nH 0 0 0.96\n[GEOCONV]\nenergy\n-76.0\n-76.1\nmax-force\n0.1\n0.0\n",
        "w.molden");
    CHECK_EQ(d.vibrations.modes.size(), 2u);
    CHECK(d.vibrations.modes[1].imaginary());
    CHECK_NEAR(d.vibrations.modes[0].ir_intensity, 67, 1e-12);
    CHECK_EQ(d.sequences.at(0).frames.size(), 2u);
    CHECK_NEAR(d.sequences[0].frames[1].energy, -76.1, 1e-12);
    CHECK_THROWS(read_text("[Molden Format]\n[Atoms] AU\nH 1 1 0 0 0\n[STO]\n1 0 0 0 0 1.0 1.0\n", "s.molden"), ReadError, "Slater");
    CHECK_THROWS(read_text("[Molden Format]\n[Atoms] AU\nH 1 1 0 0 0\n[GTO]\n1 0\nk 1 1.0\n1.0 1.0\n", "s.molden"), ReadError, "“k” functions");
    CHECK_THROWS(read_text("[Molden Format]\n[Title]\nempty\n", "s.molden"), ReadError, "no atoms");
}

TEST(gaussian_output) {
    const auto geometry = [](double z) {
        char s[600];
        std::snprintf(s, sizeof s,
                      "                         Standard orientation:                         \n ----\n Center     Atomic      Atomic             Coordinates (Angstroms)\n Number     Number       Type             X           Y           Z\n ----\n"
                      "      1          8           0        0.000000    0.000000    %.6f\n      2          1           0        0.000000    0.757000   -0.470000\n      3          1           0        0.000000   -0.757000   -0.470000\n ----\n", z);
        return std::string(s);
    };
    const std::string log = " Entering Gaussian System, Link 0=g16\n ------\n #p hf/6-31g(d) opt freq\n ------\n Charge =  0 Multiplicity = 1\n Berny optimization.\n" + geometry(0.20) + " SCF Done:  E(RHF) =  -76.0098       A.U. after   9 cycles\n" + geometry(0.12) +
        " SCF Done:  E(RHF) =  -76.0107       A.U. after   9 cycles\n" + geometry(0.12) + " SCF Done:  E(RHF) =  -76.0107464   A.U. after   1 cycles\n"
        " Harmonic frequencies (cm**-1), IR intensities (KM/Mole), Raman scattering\n                      1                      2\n                     A1                     B2\n Frequencies --   1826.5                 4188.0\n Red. masses --      1.0823                 1.0800\n"
        " Frc consts  --      2.1000                11.2000\n IR Inten    --    107.2000                58.1000\n  Atom  AN      X      Y      Z        X      Y      Z\n     1   8     0.00   0.00   0.07     0.00   0.07   0.00\n     2   1     0.00  -0.43  -0.56     0.00  -0.56   0.43\n     3   1     0.00   0.43  -0.56     0.00  -0.56  -0.43\n\n";
    const Document d = read_text(log, "water.log");
    CHECK_EQ(d.program, "Gaussian");
    CHECK_EQ(d.level, "hf/6-31g(d)");
    CHECK_EQ(d.sequences.at(0).frames.size(), 2u);   // the last geometry is there twice
    CHECK_NEAR(d.sequences[0].frames[1].energy, -76.0107464, 1e-12);
    CHECK_EQ(d.vibrations.modes.size(), 2u);
    CHECK_EQ(d.vibrations.modes[1].symmetry, "B2");
    CHECK_NEAR(d.vibrations.modes[0].ir_intensity, 107.2, 1e-12);
    CHECK_NEAR(d.vibrations.modes[0].displacement[1].y, -0.43, 1e-12);
    CHECK(d.has_charge);
}

TEST(orca_output) {
    const std::string out =
        "                                 *****************\n                                 * O   R   C   A *\n                                 *****************\n|  1> ! HF def2-SVP Freq\n Total Charge           Charge          ....    0\n Multiplicity           Mult            ....    1\n"
        "---------------------------------\nCARTESIAN COORDINATES (ANGSTROEM)\n---------------------------------\n  H      0.000000    0.000000    0.000000\n  F      0.000000    0.000000    0.920000\n\n"
        "FINAL SINGLE POINT ENERGY       -99.940000000000\n\n-----------------------\nVIBRATIONAL FREQUENCIES\n-----------------------\n\n   0:         0.00 cm**-1\n   1:         0.00 cm**-1\n   2:         0.00 cm**-1\n   3:         0.00 cm**-1\n   4:         0.00 cm**-1\n   5:      4400.10 cm**-1\n\n"
        "------------\nNORMAL MODES\n------------\n\nThese modes are the Cartesian displacements weighted\n\n                  0          1          2          3          4          5\n      0       0.0  0.0  0.0  0.0  0.0  0.0\n      1       0.0  0.0  0.0  0.0  0.0  0.0\n      2       0.0  0.0  0.0  0.0  0.0  -0.9986\n      3       0.0  0.0  0.0  0.0  0.0  0.0\n      4       0.0  0.0  0.0  0.0  0.0  0.0\n      5       0.0  0.0  0.0  0.0  0.0  0.0530\n\n\n"
        "-----------\nIR SPECTRUM\n-----------\n\n Mode   freq       eps      Int      T**2         TX        TY        TZ\n       cm**-1   L/(mol*cm) km/mol    a.u.\n----------------------------------------------------------------------------\n  5:   4400.10   0.026000  131.40  0.001844  ( 0.0  0.0  0.042)\n\n";
    const Document d = read_text(out, "hf.out");
    CHECK_EQ(d.program, "ORCA");
    CHECK_EQ(d.level, "HF/def2-SVP");
    CHECK_EQ(d.vibrations.modes.size(), 1u);
    CHECK_NEAR(d.vibrations.modes[0].displacement[0].z, -0.9986, 1e-12);
    CHECK_NEAR(d.vibrations.modes[0].ir_intensity, 131.4, 1e-12);
}

TEST(formats_are_recognised_by_content) {
    CHECK_EQ(read_text("1\n\nHe 0 0 0\n", "no-extension").format, "XYZ");
    CHECK_EQ(read_text("[Molden Format]\n[Atoms] AU\nH 1 1 0 0 0\n", "orca.molden.input").format, "Molden");
    CHECK_EQ(read_text("# HF/3-21G\n\nt\n\n0 1\nHe 0.0 0.0 0.0\n\n", "job.txt").format, "Gaussian input");
    CHECK_THROWS(read_text("some words\n", "notes.doc"), ReadError, "does not know this kind of file (.doc)");
    CHECK_THROWS(read_text(std::string("ab\0cd", 5), "job.chk"), ReadError, "formchk");
    CHECK_THROWS(read_text("Q-Chem job\n", "job.out"), ReadError, "no program ΨView knows");
    CHECK_THROWS(read_file("/nonexistent/file.xyz"), ReadError, "cannot be opened");
}

TEST(written_files_can_be_read) {
    const Document d = read_file(EXAMPLES "water.out");
    const Document x = read_text(write_xyz(d, d.positions, "water"), "w.xyz");
    CHECK_EQ(x.atoms.size(), 3u);
    CHECK_NEAR(distance(x.positions[1], d.positions[1]), 0, 1e-7);
    const Document s = read_text(write_xyz(d, d.sequences.at(0)), "w.xyz");
    CHECK_EQ(s.sequences.at(0).frames.size(), d.sequences[0].frames.size());
    CHECK_NEAR(s.sequences[0].frames[1].energy, d.sequences[0].frames[1].energy, 1e-9);
    Grid g = Grid::over({{-1, -2, -3}, {1, 2, 3}}, 1);
    std::vector<float> v;
    for (std::size_t i = 0; i < g.size(); ++i) v.push_back(static_cast<float>(i) - 20.5f);
    const Document c = read_text(write_cube(d, d.positions, g, v, "HOMO", 5), "w.cube");
    CHECK_EQ(c.volumes.at(0)->title, "Orbital 5");
    const Volume& w = *c.volumes[0];
    CHECK_EQ(w.values.size(), v.size());
    CHECK_NEAR(w.values[w.grid.index(2, 1, 0)], v[g.index(0, 1, 2)], 1e-4);
    CHECK_NEAR(distance(w.grid.point(2, 1, 0), g.point(0, 1, 2)), 0, 1e-6);
}

TEST(molden_geometries_with_other_atoms) {
    const std::string h2 = "2\n\nH 0 0 0\nH 0 0 0.74\n", longer = "2\n\nH 0 0 0\nH 0 0 0.80\n", h3 = "3\n\nH 0 0 0\nH 0 0 1\nH 0 0 2\n";
    const Document d = read_text("[Molden Format]\n[Atoms] Angs\nH 1 1 0 0 0\nH 2 1 0 0 0.74\n[GEOMETRIES] XYZ\n" + h2 + h3 + longer, "h2.molden");
    CHECK_EQ(d.sequences.size(), 1u);
    CHECK_EQ(d.sequences.at(0).frames.size(), 2u);
    CHECK_EQ(d.warnings.size(), 1u);
    CHECK_EQ(d.warnings.at(0), "1 geometry of the file with another number of atoms is not shown.");
}

TEST_MAIN
