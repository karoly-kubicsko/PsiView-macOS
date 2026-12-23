// Bonds, bond orders, angles, alignment, the first view.
#include "check.h"
#include "psiview/chemistry.h"
#include "psiview/elements.h"
#include "psiview/readers.h"

using namespace psiview;

namespace {

Document molecule(const std::string& xyz) {
    std::size_t n = 0;
    for (char c : xyz) n += c == '\n';
    return read_text(std::to_string(n) + "\n\n" + xyz, "m.xyz");
}
std::string orders(const Document& d) {
    std::string s;
    for (const Bond& b : d.bonds) s += d.symbol(static_cast<std::size_t>(b.a)) + (b.order == 4 ? ":" : (b.order == 3 ? "#" : (b.order == 2 ? "=" : "-"))) + d.symbol(static_cast<std::size_t>(b.b)) + " ";
    return s;
}

}  // namespace

TEST(elements) {
    CHECK_EQ(atomic_number("cl"), 17);
    CHECK_EQ(atomic_number("OG"), 118);
    CHECK_EQ(atomic_number("D"), 1);
    CHECK_EQ(atomic_number("Q"), 0);
    CHECK_EQ(std::string(element_symbol(0)), "X");
    CHECK_EQ(std::string(element_symbol(500)), "X");
    for (int Z = 1; Z <= kElements; ++Z) {
        CHECK_EQ(atomic_number(element_symbol(Z)), Z);
        CHECK(covalent_radius(Z) > 0.3 && covalent_radius(Z) < 2.7);
        CHECK(van_der_waals_radius(Z) > 0.9 * covalent_radius(Z));   // uranium: 1.86 Å (Bondi) and 1.96 Å
        CHECK(atomic_mass(Z) > Z * 0.99);
    }
}

TEST(bond_orders) {
    CHECK_EQ(orders(molecule("C 0 0 0\nO 0 0 1.16\nO 0 0 -1.16\n")), "C=O C=O ");
    CHECK_EQ(orders(molecule("C 0 0 0\nO 0 0 1.128\n")), "C#O ");
    CHECK_EQ(orders(molecule("N 0 0 0\nN 0 0 1.10\n")), "N#N ");
    CHECK_EQ(orders(molecule("N 0 0 0\nN 0 0 1.128\nO 0 0 2.312\n")), "N#N N-O ");
    CHECK_EQ(orders(molecule("O 0 0 0\nO 0 0 1.21\n")), "O=O ");
    CHECK_EQ(orders(molecule("H 0 0 0\nC 0 0 1.066\nN 0 0 2.219\n")), "H-C C#N ");
    CHECK_EQ(orders(molecule("H 0 0 0\nC 0 0 1.06\nC 0 0 2.263\nH 0 0 3.323\n")), "H-C C#C C-H ");
    CHECK_EQ(orders(molecule("C 0 0 0\nH 0.63 0.63 0.63\nH -0.63 -0.63 0.63\nH 0.63 -0.63 -0.63\nH -0.63 0.63 -0.63\n")), "C-H C-H C-H C-H ");
    int aromatic = 0;
    const Document benzene = read_file(EXAMPLES "benzene.out");
    for (const Bond& b : benzene.bonds) aromatic += b.order == 4;
    CHECK_EQ(aromatic, 6);
    CHECK_EQ(benzene.bonds.size(), 12u);
    // cyclohexane has a ring, but no aromatic one
    const Document c6h12 = molecule("C 1.45 0.0 0.25\nC 0.73 1.26 -0.25\nC -0.73 1.26 0.25\nC -1.45 0.0 -0.25\nC -0.73 -1.26 0.25\nC 0.73 -1.26 -0.25\n");
    CHECK_EQ(c6h12.bonds.size(), 6u);
    for (const Bond& b : c6h12.bonds) CHECK_EQ(b.order, 1);
}

TEST(bonds_of_unusual_molecules) {
    // H₃⁺, 0.87 Å: three bonds
    CHECK_EQ(molecule("H 0 0.503 0\nH 0.435 -0.25 0\nH -0.435 -0.25 0\n").bonds.size(), 3u);
    // a stretched molecule stays in one piece, two molecules do not become one
    CHECK_EQ(molecule("H 0 0 0\nH 0 0 1.2\n").bonds.size(), 1u);
    CHECK_EQ(molecule("He 0 0 0\nHe 0 0 3.0\n").bonds.size(), 0u);
    CHECK_EQ(molecule("Ar 0 0 0\n").bonds.size(), 0u);
}

TEST(large_structures) {
    // 20 × 20 × 20 atoms, each bonded to its neighbours: the search does not compare every pair
    std::vector<Atom> atoms(8000, Atom{6, {}, kNone});
    std::vector<Vec3> p;
    for (int i = 0; i < 20; ++i)
        for (int j = 0; j < 20; ++j)
            for (int k = 0; k < 20; ++k) p.push_back(Vec3{1.5 * i, 1.5 * j, 1.5 * k} / kBohrInAngstrom);
    CHECK_EQ(find_bonds(atoms, p).size(), 3u * 19 * 20 * 20);
}

TEST(angles) {
    CHECK_NEAR(measure_angle({1, 0, 0}, {0, 0, 0}, {0, 2, 0}), 90, 1e-12);
    CHECK_NEAR(measure_angle({1, 0, 0}, {0, 0, 0}, {-1, 1e-9, 0}), 180, 1e-6);
    // positive clockwise, seen along the middle bond (IUPAC)
    CHECK_NEAR(*measure_dihedral({1, 0, 0}, {0, 0, 0}, {0, 0, 1}, {0, 1, 1}), 90, 1e-12);
    CHECK_NEAR(*measure_dihedral({1, 0, 0}, {0, 0, 0}, {0, 0, 1}, {0, -1, 1}), -90, 1e-12);
    CHECK(!measure_dihedral({0, 0, -1}, {0, 0, 0}, {0, 0, 1}, {0, 1, 1}));
}

TEST(alignment) {
    const std::vector<Vec3> x{{0, 0, 0}, {1, 0.2, 0}, {0, 2, 0.5}, {-0.7, 0.3, 3}};
    const Quat q = Quat::axis_angle({0.3, -1, 0.5}, 2.1);
    std::vector<Vec3> y;
    for (const Vec3& r : x) y.push_back(q.rotate(r) + Vec3{3, -1, 2});
    const std::vector<Vec3> z = align(x, y, {6, 1, 1, 8});
    for (std::size_t i = 0; i < x.size(); ++i) CHECK_NEAR(distance(z[i], y[i]), 0, 1e-10);
    // a mirror image stays one: distances of the molecule are kept
    std::vector<Vec3> mirror = y;
    for (Vec3& r : mirror) r.x = -r.x;
    const std::vector<Vec3> w = align(x, mirror, {});
    CHECK_NEAR(distance(w[1], w[3]), distance(x[1], x[3]), 1e-10);
    CHECK(distance(w[3], mirror[3]) > 0.05);
}

TEST(first_view) {
    // water in its plane, the oxygen on top
    const Document d = read_file(EXAMPLES "water.out");
    const Orientation o = standard_orientation(d.positions, d.atoms);
    CHECK(o.planar);
    CHECK_NEAR(length(cross(o.right, o.up) - o.toward), 0, 1e-12);
    CHECK(dot(d.positions[0] - o.centre, o.up) > 0);
    for (const Vec3& p : d.positions) CHECK_NEAR(dot(p - o.centre, o.toward), 0, 1e-6);
    // single atoms, two atoms, atoms on one spot: some view, no error
    for (const std::vector<Vec3>& p : {std::vector<Vec3>{{1, 2, 3}}, std::vector<Vec3>{{0, 0, 0}, {0, 0, 2}}, std::vector<Vec3>{{0, 0, 0}, {0, 0, 0}}}) {
        const Orientation u = standard_orientation(p, std::vector<Atom>(p.size(), Atom{6, {}, kNone}));
        CHECK_NEAR(length(u.right), 1, 1e-12);
        CHECK_NEAR(length(cross(u.right, u.up) - u.toward), 0, 1e-12);
    }
}

TEST_MAIN
