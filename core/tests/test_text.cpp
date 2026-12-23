// Numbers and texts, also where the decimal sign of the user's language is a comma.
#include <clocale>

#include "check.h"
#include "psiview/document.h"
#include "psiview/math.h"
#include "psiview/text.h"
#include "psiview/writers.h"

using namespace psiview;

TEST(numbers_are_read) {
    double x = 0;
    CHECK(to_number("1.5", x) && x == 1.5);
    CHECK(to_number("-0.123456789012D+02", x));
    CHECK_NEAR(x, -12.3456789012, 1e-12);
    CHECK(to_number(".5e-3", x) && x == 0.5e-3);
    CHECK(to_number("0.123-101", x));   // Fortran without the letter of the exponent
    CHECK_NEAR(x / 0.123e-101, 1, 1e-12);
    for (const char* bad : {"", "abc", "1.5x", "nan", "inf", "0x10", "1,5", "1.2.3", "--1", "1e999"}) CHECK(!to_number(bad, x));
    long n = 0;
    CHECK(to_integer("-42", n) && n == -42);
    for (const char* bad : {"", "4.2", "99999999999999999999", "x"}) CHECK(!to_integer(bad, n));
}

TEST(the_language_of_the_user_does_not_matter) {
    // Hungarian and German write 1,5
    bool found = false;
    for (const char* name : {"hu_HU.UTF-8", "hu_HU.utf8", "de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8"}) {
        if (!std::setlocale(LC_ALL, name)) continue;
        char probe[16];
        std::snprintf(probe, sizeof probe, "%.1f", 1.5);
        if (std::string(probe) != "1,5") continue;
        found = true;
        double x = 0;
        CHECK(to_number("1.5", x) && x == 1.5);
        CHECK_EQ(format("%.3f", 2.25), "2.250");
        CHECK_EQ(pretty(-0.5, 2), "−0.50");
        Document d;
        d.atoms = {{8, {}, kNone}};
        d.positions = {{1, 2, 3}};
        CHECK(write_xyz(d, d.positions, "one atom").find(',') == std::string::npos);
        std::snprintf(probe, sizeof probe, "%.1f", 1.5);
        CHECK_EQ(std::string(probe), "1,5");   // the setting of the program is as it was
        break;
    }
    std::setlocale(LC_ALL, "C");
    if (!found) std::printf("  (no language with a decimal comma is installed here)\n");
}

TEST(lines_of_every_system) {
    const Lines l("\xEF\xBB\xBF" "one\r\ntwo\rthree\n\nfive");
    CHECK_EQ(l.count(), 5u);
    CHECK_EQ(std::string(l[0]), "one");
    CHECK_EQ(std::string(l[1]), "two");
    CHECK_EQ(std::string(l[3]), "");
    CHECK_EQ(std::string(l[4]), "five");
    CHECK_EQ(std::string(l[9]), "");
    CHECK_EQ(fields(" a, b\tc  d ").size(), 4u);
}

TEST(pretty_numbers) {
    CHECK_EQ(pretty(-1.25, 1), "−1.2");
    CHECK_EQ(pretty(-0.00001, 3), "0.000");
    CHECK_EQ(pretty(3, 0), "3");
}

TEST(titles) {
    CHECK_EQ(plain_title("CO$_2$"), "CO₂");
    CHECK_EQ(plain_title("NH$_4^+$ in water"), "NH₄⁺ in water");
    CHECK_EQ(plain_title("SO$_{4}^{2-}$"), "SO₄²⁻");
    CHECK_EQ(plain_title("$\\pi$ complex_1"), "π complex_1");
    CHECK_EQ(plain_title("unfinished $_"), "unfinished _");
    CHECK_EQ(unicode_formula("C10H8"), "C₁₀H₈");
    Document d;
    for (int Z : {8, 1, 6, 1, 6, 1, 1, 1, 1}) d.atoms.push_back({Z, {}, kNone});
    CHECK_EQ(d.formula(), "C₂H₆O");
    d.charge = -2;
    CHECK_EQ(d.formula(), "C₂H₆O²⁻");
    d.atoms = {{8, {}, kNone}, {1, {}, kNone}, {1, {}, kNone}, {1, {}, kNone}, {0, {}, kNone}};
    d.charge = 1;
    CHECK_EQ(d.formula(), "H₃O⁺");
}

TEST(rotations) {
    const Quat q = Quat::axis_angle({1, 2, 3}, 0.7);
    const Vec3 v{0.3, -1.2, 2.5}, w = q.rotate(v);
    CHECK_NEAR(length(w), length(v), 1e-14);
    CHECK_NEAR(distance(q.conjugate().rotate(w), v), 0, 1e-14);
    const Vec3 x = q.rotate({1, 0, 0}), y = q.rotate({0, 1, 0}), z = q.rotate({0, 0, 1});
    CHECK_NEAR(distance(Quat::from_axes(x, y, z).rotate(v), w), 0, 1e-14);
    // half turns, where a component of the quaternion vanishes
    for (const Vec3& axis : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}, Vec3{1, 1, 0}}) {
        const Quat h = Quat::axis_angle(axis, kPi);
        CHECK_NEAR(distance(Quat::from_axes(h.rotate({1, 0, 0}), h.rotate({0, 1, 0}), h.rotate({0, 0, 1})).rotate(v), h.rotate(v)), 0, 1e-12);
    }
    CHECK_NEAR(distance(slerp({}, q, 0.5).rotate(v), Quat::axis_angle({1, 2, 3}, 0.35).rotate(v)), 0, 1e-14);
}

TEST(eigenvectors) {
    const std::array<std::array<double, 3>, 3> a{{{4, 1, -2}, {1, 3, 0.5}, {-2, 0.5, 1}}};
    const Eigen3 e = symmetric_eigen(a);
    CHECK(e.values[0] >= e.values[1] && e.values[1] >= e.values[2]);
    CHECK_NEAR(e.values[0] + e.values[1] + e.values[2], 8, 1e-12);
    for (std::size_t k = 0; k < 3; ++k) {
        Vec3 av;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) av[i] += a[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] * e.vectors[k][j];
        CHECK_NEAR(distance(av, e.vectors[k] * e.values[k]), 0, 1e-12);
    }
}

TEST(hundredths) {
    for (const auto& [x, text] : {std::pair<long, const char*>{0, "0"}, {5, ".05"}, {-7, "-.07"}, {50, ".5"}, {100, "1"}, {-1250, "-12.5"}, {123456, "1234.56"}}) {
        std::string s;
        put_hundredths(s, x);
        CHECK_EQ(s, text);
    }
}

TEST_MAIN
