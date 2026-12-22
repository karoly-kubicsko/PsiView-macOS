// Damaged files: whatever is in them, the readers read them or say what is wrong; they never crash. (Run it with
// -DPSIVIEW_SANITIZE=address,undefined to see more.)
#include <random>

#include "check.h"
#include "psiview/analysis.h"
#include "psiview/readers.h"

using namespace psiview;

namespace {

struct Count {
    int read = 0, refused = 0;
};

void attempt(const std::string& content, const std::string& name, Count& n) {
    try {
        const Document d = read_text(content, name);
        // what came through must be usable
        CHECK_EQ(d.atoms.size(), d.positions.size());
        for (const OrbitalSet& s : d.orbitals.sets)
            for (const auto& c : s.coefficients) CHECK_EQ(c.size(), static_cast<std::size_t>(d.orbitals.basis.size));
        for (const Bond& b : d.bonds) CHECK(b.a >= 0 && b.b > b.a && static_cast<std::size_t>(b.b) < d.atoms.size());
        if (!d.orbitals.empty() && d.orbitals.basis.size < 100) {
            const auto f = make_field(d, {FieldKind::orbital, 0, 0});
            (void)f->value({0.3, 0.2, 0.1});
        }
        ++n.read;
    } catch (const ReadError& e) {
        CHECK(std::string(e.what()).size() > 10);
        ++n.refused;
    }
}

}  // namespace

TEST(cut_and_changed_files) {
    struct Sample {
        std::string path, name;
    };
    const std::vector<Sample> samples = {
        {TEST_DATA "no2-uhf-631g.molden", "a.molden"}, {TEST_DATA "water-density.cube", "a.cube"}, {EXAMPLES "oxygen.out", "a.out"}, {EXAMPLES "inputs/formaldehyde.xyz", "a.xyz"},
        {EXAMPLES "inputs/ethylene.inp", "a.inp"}};
    std::mt19937 random(7);
    for (const Sample& s : samples) {
        const std::string whole = check::load(s.path);
        Count n;
        attempt(whole, s.name, n);
        CHECK_EQ(n.read, 1);
        const int rounds = 120;
        for (int k = 0; k < rounds; ++k) {
            // the beginning only
            attempt(whole.substr(0, random() % whole.size()), s.name, n);
            // some characters changed, some of them digits
            std::string changed = whole;
            const std::size_t part = std::min<std::size_t>(whole.size(), k % 2 ? 1500 : whole.size());
            for (int c = 0; c < 1 + k % 7; ++c) changed[random() % part] = "0123456789-+.eE \n[]{}\"x,:\xFF"[random() % 26];
            attempt(changed, s.name, n);
            // a piece taken out
            std::string gap = whole;
            const std::size_t at = random() % gap.size();
            gap.erase(at, random() % 400);
            attempt(gap, s.name, n);
        }
        std::printf("  %-10s %d read, %d refused\n", s.name.c_str(), n.read, n.refused);
    }
}

TEST(small_texts_under_every_name) {
    Count n;
    for (const std::string& e : file_extensions())
        for (const std::string& text : {std::string("1"), std::string("\n\n\n"), std::string("-1\n-1\n-1\n-1 -1 -1 -1\n"), std::string("[atoms]\n[gto]\n[mo]\n"), std::string("{}"), std::string("[]"),
                                        std::string("#\n\n\n"), std::string("* xyz 0 1\n*"), std::string("ATOM\nHETATM\nCONECT\n"), std::string("@<TRIPOS>ATOM\n@<TRIPOS>BOND\n"), std::string(300, '9'),
                                        std::string("\n\n\n999999999V2000\n"), std::string("M  V30 BEGIN ATOM\n"), std::string(2000, '[')})
            attempt(text, "x." + e, n);
    CHECK_EQ(n.read, 0);
}

TEST_MAIN
