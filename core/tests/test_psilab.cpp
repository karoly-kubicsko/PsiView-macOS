// The results of ΨLab: the example files, one for every kind of calculation.
#include "check.h"
#include "psiview/analysis.h"
#include "psiview/readers.h"

using namespace psiview;

TEST(every_set_of_orbitals_is_orthonormal) {
    for (const char* name : {"benzene", "water", "caffeine", "formaldehyde", "ethylene", "allyl-radical", "oxygen", "lithium-hydride", "ammonia-inversion", "hydrogen-peroxide-torsion"}) {
        const Document d = read_file(std::string(EXAMPLES) + name + ".out");
        CHECK(!d.orbitals.empty());
        CHECK(d.warnings.empty());
        CHECK(d.program.find("ΨLab") == 0);
        for (const OrbitalSet& s : d.orbitals.sets) CHECK_NEAR(orthonormality_error(d.orbitals.basis, s.coefficients), 0, 1e-9);
    }
}

TEST(water) {
    const Document d = read_file(EXAMPLES "water.out");
    CHECK_EQ(d.title, "H₂O");
    CHECK_EQ(d.level, "CCSD/aug-cc-pVDZ");
    CHECK_EQ(d.sequences.size(), 1u);
    CHECK(d.sequences[0].kind == Sequence::Kind::optimisation);
    CHECK_EQ(d.vibrations.modes.size(), 3u);
    CHECK_EQ(d.orbitals.sets[0].orbitals[4].label, "HOMO");
    CHECK_EQ(d.orbitals.sets[0].orbitals[3].label, "HOMO−1");
    // the last step is the geometry of the orbitals, in the same orientation
    const std::vector<Vec3>& last = d.sequences[0].frames.back().positions;
    for (std::size_t i = 0; i < 3; ++i) CHECK_NEAR(distance(last[i], d.positions[i]), 0, 1e-4);
}

TEST(open_shells) {
    const Document o2 = read_file(EXAMPLES "oxygen.out");
    CHECK_EQ(o2.orbitals.sets.size(), 2u);
    CHECK(o2.orbitals.sets[1].spin == OrbitalSet::Spin::beta);
    CHECK_EQ(o2.multiplicity, 3);
    CHECK_EQ(derived_fields(o2).size(), 3u);
    const Document allyl = read_file(EXAMPLES "allyl-radical.out");
    // the spin density adds up to one electron
    const auto f = std::make_shared<Document>(allyl);
    const auto spin = make_field(*f, {FieldKind::spin, -1, 0});
    Box box = spin->extent(1e-5);
    const Grid g = Grid::over(box, 0.35);
    double sum = 0;
    for (float v : spin->sample(g)) sum += static_cast<double>(v) * g.cell();
    CHECK_NEAR(sum, 1, 0.01);
}

TEST(natural_orbitals) {
    const Document d = read_file(EXAMPLES "lithium-hydride.out");
    CHECK_EQ(d.orbitals.sets.size(), 2u);
    CHECK(d.orbitals.sets[1].natural);
    CHECK(!has(d.orbitals.sets[1].orbitals[0].energy));
    CHECK(d.orbitals.sets[1].orbitals[1].occupation > 1.9);
    CHECK_EQ(d.orbitals.sets[1].title, "Full-CI natural orbitals");
}

TEST(transition_state_and_scan) {
    const Document ts = read_file(EXAMPLES "ammonia-inversion.out");
    CHECK(ts.sequences.at(0).kind == Sequence::Kind::transition_state);
    int imaginary = 0;
    for (const NormalMode& m : ts.vibrations.modes) imaginary += m.imaginary();
    CHECK_EQ(imaginary, 1);
    const Document scan = read_file(EXAMPLES "hydrogen-peroxide-torsion.out");
    CHECK(scan.sequences.at(0).kind == Sequence::Kind::scan);
    CHECK_EQ(scan.sequences[0].frames.size(), 19u);
    CHECK_EQ(scan.sequences[0].frames[6].label, "D(H3–O1–O2–H4) = 60.0°");
}

TEST(messages) {
    CHECK_THROWS(read_text("ΨLab 12.0\nno archive\n", "old.out"), ReadError, "no archive");
    CHECK_THROWS(read_text("{\"archive\": {\"kind\": \"nuclear-motion\"}}", "n.json"), ReadError, "nuclear-motion");
    CHECK_THROWS(read_text("{\"molecule\": 3", "n.json"), ReadError, "damaged");
    CHECK_THROWS(read_text("{\"error\": \"SCF did not converge\"}", "n.json"), ReadError, "SCF did not converge");
    CHECK_THROWS(read_text("[1, 2]", "n.json"), ReadError, "");
    // the same results as JSON and as an output file
    const std::string text = check::load(EXAMPLES "formaldehyde.out");
    const std::size_t a = text.find('\n', text.find("@@PSILAB-ARCHIVE-BEGIN")), b = text.find("@@PSILAB-ARCHIVE-END");
    std::string json = text.substr(a, b - a);
    json.erase(std::remove(json.begin(), json.end(), '\n'), json.end());
    CHECK_EQ(read_text(json, "f.json").orbitals.basis.size, read_text(text, "f.out").orbitals.basis.size);
}

TEST_MAIN
