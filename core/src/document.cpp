#include "psiview/document.h"

#include <cctype>
#include <map>

#include "psiview/elements.h"

namespace psiview {

namespace {

const char* const kSub[] = {"₀", "₁", "₂", "₃", "₄", "₅", "₆", "₇", "₈", "₉"};
const char* const kSuper[] = {"⁰", "¹", "²", "³", "⁴", "⁵", "⁶", "⁷", "⁸", "⁹"};

std::string shifted(char c, bool up) {
    if (c >= '0' && c <= '9') return (up ? kSuper : kSub)[c - '0'];
    if (c == '+') return up ? "⁺" : "₊";
    if (c == '-') return up ? "⁻" : "₋";
    if (up && c == '*') return "*";
    return std::string(1, c);
}

}  // namespace

std::string Document::symbol(std::size_t i) const { return i < atoms.size() ? element_symbol(atoms[i].Z) : "?"; }
std::string Document::atom_name(std::size_t i) const { return symbol(i) + std::to_string(i + 1); }

double Document::nuclear_charge(std::size_t i) const {
    return i < core_charges.size() ? core_charges[i] : (i < atoms.size() ? atoms[i].Z : 0);
}

std::string Document::formula() const {
    // Hill order: carbon, hydrogen, then by the alphabet; without carbon all by the alphabet
    std::map<std::string, int> count;
    for (const Atom& a : atoms)
        if (a.Z > 0) ++count[element_symbol(a.Z)];
    std::string out;
    const auto put = [&](const std::string& s) {
        const auto it = count.find(s);
        if (it == count.end()) return;
        out += s;
        if (it->second > 1)
            for (char c : std::to_string(it->second)) out += shifted(c, false);
        count.erase(it);
    };
    if (count.count("C")) {
        put("C");
        put("H");
    }
    while (!count.empty()) put(count.begin()->first);
    if (charge != 0) {
        const int q = std::abs(charge);
        if (q > 1)
            for (char c : std::to_string(q)) out += shifted(c, true);
        out += shifted(charge > 0 ? '+' : '-', true);
    }
    return out;
}

std::string unicode_formula(const std::string& text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const bool after = i > 0 && (std::isalpha(static_cast<unsigned char>(text[i - 1])) || text[i - 1] == ')' ||
                                     std::isdigit(static_cast<unsigned char>(text[i - 1])));
        out += std::isdigit(static_cast<unsigned char>(c)) && after ? shifted(c, false) : std::string(1, c);
    }
    return out;
}

std::string plain_title(const std::string& latex) {
    static const std::map<std::string, std::string> names = {
        {"alpha", "α"}, {"beta", "β"}, {"gamma", "γ"}, {"delta", "δ"}, {"Delta", "Δ"}, {"pi", "π"}, {"Pi", "Π"},
        {"sigma", "σ"}, {"Sigma", "Σ"}, {"mu", "μ"}, {"eta", "η"}, {"omega", "ω"}, {"Psi", "Ψ"}, {"psi", "ψ"},
        {"cdot", "·"}, {"bullet", "•"}, {"dagger", "†"}, {"ddagger", "‡"}, {"times", "×"}, {"degree", "°"}};
    std::string out;
    bool math = false;
    for (std::size_t i = 0; i < latex.size(); ++i) {
        const char c = latex[i];
        if (c == '$') {
            math = !math;
        } else if (math && (c == '_' || c == '^') && i + 1 < latex.size()) {
            const bool up = c == '^';
            if (latex[i + 1] == '{') {
                std::size_t k = i + 2;
                while (k < latex.size() && latex[k] != '}') out += shifted(latex[k++], up);
                i = k;
            } else {
                out += shifted(latex[++i], up);
            }
        } else if (c == '\\' && math) {
            std::size_t k = i + 1;
            while (k < latex.size() && std::isalpha(static_cast<unsigned char>(latex[k]))) ++k;
            const std::string word = latex.substr(i + 1, k - i - 1);
            const auto it = names.find(word);
            if (it != names.end()) out += it->second;
            i = k == i + 1 ? i + 1 : k - 1;
        } else if (math && (c == '{' || c == '}')) {
            continue;
        } else {
            out += c;
        }
    }
    return out;
}

}  // namespace psiview
