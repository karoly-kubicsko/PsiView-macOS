// Orbitals, densities and potentials against PySCF (core/tests/reference/make_reference.py) and exact solutions.
#include <nlohmann/json.hpp>
#include <random>

#include "check.h"
#include "psiview/analysis.h"
#include "psiview/potential.h"
#include "psiview/readers.h"

using namespace psiview;
using nlohmann::json;

TEST(values_agree_with_pyscf) {
    const json reference = json::parse(check::load(TEST_DATA "pyscf_reference.json"));
    for (const json& m : reference["molecules"]) {
        const std::string name = m["name"];
        const Document d = read_file(TEST_DATA + name + ".molden");
        CHECK_EQ(d.orbitals.basis.size, m["functions"].get<int>());
        CHECK(d.warnings.empty());
        std::vector<Vec3> p;
        for (const json& q : m["points"]) p.push_back({q[0], q[1], q[2]});
        // orbitals
        CHECK_EQ(d.orbitals.sets.size(), m["orbitals"].size());
        double worst = 0;
        for (std::size_t s = 0; s < m["orbitals"].size(); ++s)
            for (std::size_t k = 0; k < m["orbitals"][s].size(); ++k) {
                const auto f = make_field(d, {FieldKind::orbital, static_cast<int>(s), static_cast<int>(k)});
                for (std::size_t i = 0; i < p.size(); ++i) worst = std::max(worst, std::fabs(f->value(p[i]) - m["orbitals"][s][k][i].get<double>()));
            }
        CHECK_NEAR(worst, 0, 2e-6);   // PySCF writes its Molden files with that many digits
        // the electron density, its integral and the potential
        const auto rho = make_field(d, {FieldKind::density, -1, 0}), v = make_field(d, {FieldKind::potential, -1, 0});
        double electrons = -d.charge;
        for (const Atom& a : d.atoms) electrons += a.Z;
        CHECK_NEAR(rho->integral, electrons, 1e-9);
        double density = 0, potential = 0, spin = 0;
        for (std::size_t i = 0; i < p.size(); ++i) {
            density = std::max(density, std::fabs(rho->value(p[i]) - m["density"][i].get<double>()) / (1 + rho->value(p[i])));
            potential = std::max(potential, std::fabs(v->value(p[i]) - m["potential"][i].get<double>()));
        }
        CHECK_NEAR(density, 0, 1e-5);
        CHECK_NEAR(potential, 0, 1e-5);
        if (m.contains("spin")) {
            const auto s = make_field(d, {FieldKind::spin, -1, 0});
            for (std::size_t i = 0; i < p.size(); ++i) spin = std::max(spin, std::fabs(s->value(p[i]) - m["spin"][i].get<double>()));
            CHECK_NEAR(spin, 0, 1e-5);
            CHECK(s->is_signed);
        }
        std::printf("  %-20s largest deviations: orbitals %.1e, density %.1e, potential %.1e\n", name.c_str(), worst, density, potential);
    }
}

TEST(grids_agree_with_points) {
    // the fast evaluation on a grid along the axes against the point by point one
    for (const char* name : {"hof-ccpvtz.molden", "ammonia-631gs-cart.molden", "no2-uhf-631g.molden"}) {
        const Document d = read_file(std::string(TEST_DATA) + name);
        Box box;
        for (const Vec3& p : d.positions) box.add(p);
        box.grow(4);
        const Grid g = Grid::over(box, 0.9);
        for (const FieldChoice& c : {FieldChoice{FieldKind::orbital, 0, 4}, FieldChoice{FieldKind::orbital, 0, 9}, FieldChoice{FieldKind::density, -1, 0}, FieldChoice{FieldKind::spin, -1, 0}}) {
            if (c.kind == FieldKind::spin && d.orbitals.sets.size() < 2) continue;
            const auto f = make_field(d, c);
            const std::vector<float> fast = f->sample(g);
            double worst = 0;
            for (int k = 0; k < g.n[2]; ++k)
                for (int j = 0; j < g.n[1]; ++j)
                    for (int i = 0; i < g.n[0]; ++i) {
                        const double exact = f->value(g.point(i, j, k));
                        worst = std::max(worst, std::fabs(static_cast<double>(fast[g.index(i, j, k)]) - exact) / (1 + std::fabs(exact)));
                    }
            CHECK_NEAR(worst, 0, 2e-6);
        }
    }
}

TEST(gradients_agree_with_differences) {
    const Document d = read_file(TEST_DATA "hof-ccpvtz.molden");
    const Document u = read_file(TEST_DATA "no2-uhf-631g.molden");
    std::vector<std::unique_ptr<Field>> fields;
    fields.push_back(make_field(d, {FieldKind::orbital, 0, 7}));
    fields.push_back(make_field(d, {FieldKind::density, -1, 0}));
    fields.push_back(make_field(u, {FieldKind::spin, -1, 0}));
    for (int l = 0; l < 5; ++l) fields.push_back(std::make_unique<HydrogenicField>(5, l, l - 2 > l ? 0 : l - (l > 1 ? 2 : 0), 1.5));
    for (const auto& f : fields)
        for (const Vec3& p : {Vec3{0.4, 0.9, -0.7}, Vec3{1.9, -0.6, 0.3}, Vec3{-1.2, 0.5, 1.4}}) {
            Vec3 g;
            CHECK_NEAR(f->value(p, g), f->value(p), 1e-14);
            for (int k = 0; k < 3; ++k) {
                Vec3 a = p, b = p;
                a[k] += 1e-4;
                b[k] -= 1e-4;
                CHECK_NEAR(g[k], (f->value(a) - f->value(b)) / 2e-4, 1e-6);
            }
        }
}

TEST(hydrogen_like_orbitals) {
    // the textbook formulas (atomic units)
    const Vec3 p{0.7, -0.4, 1.1};
    const double r = length(p), pi = kPi;
    CHECK_NEAR(HydrogenicField(1, 0, 0, 1).value(p), std::exp(-r) / std::sqrt(pi), 1e-14);
    CHECK_NEAR(HydrogenicField(2, 0, 0, 1).value(p), (2 - r) * std::exp(-r / 2) / (4 * std::sqrt(2 * pi)), 1e-14);
    CHECK_NEAR(HydrogenicField(2, 1, 0, 1).value(p), p.z * std::exp(-r / 2) / (4 * std::sqrt(2 * pi)), 1e-14);
    CHECK_NEAR(HydrogenicField(2, 1, 1, 1).value(p), p.x * std::exp(-r / 2) / (4 * std::sqrt(2 * pi)), 1e-14);
    CHECK_NEAR(HydrogenicField(2, 1, -1, 1).value(p), p.y * std::exp(-r / 2) / (4 * std::sqrt(2 * pi)), 1e-14);
    CHECK_NEAR(HydrogenicField(3, 2, 0, 1).value(p), (3 * p.z * p.z - r * r) * std::exp(-r / 3) / (81 * std::sqrt(6 * pi)), 1e-14);
    CHECK_NEAR(HydrogenicField(3, 2, -2, 1).value(p), std::sqrt(2 / pi) * p.x * p.y * std::exp(-r / 3) / 81, 1e-14);
    CHECK_NEAR(HydrogenicField(1, 0, 0, 3).value(p), std::pow(3, 1.5) * std::exp(-3 * r) / std::sqrt(pi), 1e-13);
    CHECK_NEAR(HydrogenicField::energy(2, 3), -9.0 / 8, 1e-15);
    // orthonormal: radial functions of the same l
    for (int l = 0; l < 4; ++l)
        for (int n = l + 1; n <= 6; ++n)
            for (int m = l + 1; m <= n; ++m) {
                double s = 0;
                const double h = 0.01;
                for (double x = h / 2; x < 160; x += h) s += HydrogenicField::radial(n, l, x, 1) * HydrogenicField::radial(m, l, x, 1) * x * x * h;
                CHECK_NEAR(s, n == m ? 1 : 0, 1e-5);
            }
    // energies and labels of the document
    const Document d = hydrogen_document(1, 4);
    CHECK_EQ(d.orbitals.sets[0].orbitals.size(), 30u);
    CHECK_EQ(d.orbitals.sets[0].orbitals[0].label, "1s");
    CHECK_EQ(d.orbitals.sets[0].orbitals[2].label, "2p x");
    CHECK_NEAR(d.orbitals.sets[0].orbitals[1].energy, -0.125, 1e-15);
    CHECK_EQ(hydrogen_document(3, 1).title, "Li²⁺");
    CHECK_THROWS(HydrogenicField(2, 2, 0, 1), std::invalid_argument, "no such");
}

TEST(quick_potentials) {
    // with multipoles for what is far away: compared with the exact sum, near the nuclei and far from them
    for (const char* name : {TEST_DATA "water-ccpvdz.molden", TEST_DATA "hof-ccpvtz.molden", EXAMPLES "caffeine.out"}) {
        const Document d = read_file(name);
        const auto v = make_field(d, {FieldKind::potential, -1, 0});
        Box box;
        for (const Vec3& p : d.positions) box.add(p);
        box.grow(6);
        std::mt19937 random(11);
        std::uniform_real_distribution<double> u(0, 1);
        double worst = 0;
        for (int k = 0; k < 150; ++k) {
            const Vec3 s = box.size(), p = k % 3 ? box.lo + Vec3{u(random) * s.x, u(random) * s.y, u(random) * s.z}
                                                  : d.positions[static_cast<std::size_t>(k) % d.positions.size()] + Vec3{u(random), u(random), u(random)} * 1.5;
            worst = std::max(worst, std::fabs(v->quick(p) - v->value(p)));
        }
        CHECK_NEAR(worst, 0, 1e-6);
        CHECK(worst > 0);   // it is another way indeed
        CHECK_NEAR(v->quick(box.centre() + Vec3{300, 0, 0}), v->value(box.centre() + Vec3{300, 0, 0}), 1e-7);
    }
}

TEST(potential_of_a_gaussian_charge) {
    // one electron in an s function: V = 1/r - erf(sqrt(2a) r)/r
    BasisSet b;
    Shell s;
    s.exponents = {0.8};
    s.coefficients = normalized_coefficients(0, {0.8}, {1});
    b.add(s);
    const PotentialField v(b, {1.0}, {{0, 0, 0}}, {1.0});
    for (double r : {0.3, 1.0, 2.5, 6.0, 15.0}) CHECK_NEAR(v.value({0, r, 0}), 1 / r - std::erf(std::sqrt(1.6) * r) / r, 1e-12);
    double f[9];
    for (double t : {0.0, 0.03, 1.7, 20.0, 35.8, 36.2, 80.0}) {
        boys(8, t, f);
        // F_m(t) by Simpson's rule on 0 ... 1
        for (int m : {0, 3, 8}) {
            double q = 0;
            const int n = 4000;
            for (int k = 0; k <= n; ++k) {
                const double u = static_cast<double>(k) / n;
                q += (k == 0 || k == n ? 1 : (k % 2 ? 4 : 2)) * std::pow(u, 2 * m) * std::exp(-t * u * u);
            }
            CHECK_NEAR(f[m], q / (3 * n), 1e-12);
        }
    }
}

TEST(volumes) {
    // PySCF's cube files against the orbital and the density from its Molden file
    const Document m = read_file(TEST_DATA "water-ccpvdz.molden"), h = read_file(TEST_DATA "water-homo.cube"), r = read_file(TEST_DATA "water-density.cube");
    CHECK_EQ(h.volumes.size(), 1u);
    CHECK(h.volumes[0]->is_signed && h.volumes[0]->kind == Volume::Kind::orbital);
    CHECK(!r.volumes[0]->is_signed && r.volumes[0]->kind == Volume::Kind::density);
    CHECK_EQ(h.atoms.size(), 3u);
    const auto homo = make_field(m, {FieldKind::orbital, 0, 4}), rho = make_field(m, {FieldKind::density, -1, 0});
    for (const auto& [volume, field] : {std::pair{h.volumes[0], homo.get()}, std::pair{r.volumes[0], rho.get()}}) {
        const Grid& g = volume->grid;
        double worst = 0;
        for (int k = 0; k < g.n[2]; ++k)
            for (int j = 0; j < g.n[1]; ++j)
                for (int i = 0; i < g.n[0]; ++i) {
                    const double exact = field->value(g.point(i, j, k));
                    worst = std::max(worst, std::fabs(static_cast<double>(volume->values[g.index(i, j, k)]) - exact) / (0.1 + std::fabs(exact)));
                }
        CHECK_NEAR(worst, 0, 1e-4);
        // the interpolation: exact at the points of the grid, close to the orbital between them
        const VolumeField f(volume);
        CHECK_NEAR(f.value(g.point(3, 4, 5)), volume->values[g.index(3, 4, 5)], 1e-7);
        const Vec3 far{2.1, 1.7, 1.9};
        CHECK_NEAR(f.value(far), field->value(far), 2e-3);
        CHECK_EQ(f.value(g.point(-2, 0, 0)), 0.0);
        Vec3 grad, exact;
        f.value(far, grad);
        field->value(far, exact);
        CHECK_NEAR(distance(grad, exact), 0, 1e-2);
    }
}

TEST(what_a_document_offers) {
    const auto closed = derived_fields(read_file(TEST_DATA "water-ccpvdz.molden"));
    CHECK_EQ(closed.size(), 2u);   // no spin density
    const auto open = derived_fields(read_file(TEST_DATA "no2-uhf-631g.molden"));
    CHECK_EQ(open.size(), 3u);
    CHECK_EQ(open[1].title, "Spin density");
    CHECK_EQ(derived_fields(hydrogen_document(1, 3)).size(), 0u);
    const Document d = read_file(TEST_DATA "water-ccpvdz.molden");
    CHECK_THROWS(make_field(d, {FieldKind::orbital, 0, 99}), std::invalid_argument, "no such orbital");
    CHECK_THROWS(make_field(d, {FieldKind::orbital, 3, 0}), std::invalid_argument, "no such orbital set");
    CHECK_THROWS(make_field(d, {FieldKind::volume, 0, 0}), std::invalid_argument, "no such volume");
}

TEST_MAIN
