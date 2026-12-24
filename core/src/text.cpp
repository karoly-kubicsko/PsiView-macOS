#include "psiview/text.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <locale.h>
#if defined(__APPLE__)
#include <xlocale.h>
#endif

namespace psiview {

namespace {

locale_t c_locale() {
    static const locale_t c = newlocale(LC_ALL_MASK, "C", static_cast<locale_t>(nullptr));
    return c;
}

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v'; }

}  // namespace

Lines::Lines(std::string_view text) {
    if (text.size() >= 3 && std::memcmp(text.data(), "\xEF\xBB\xBF", 3) == 0) text.remove_prefix(3);
    std::size_t begin = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\n' && text[i] != '\r') continue;
        lines_.push_back(text.substr(begin, i - begin));
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
        begin = i + 1;
    }
    if (begin < text.size()) lines_.push_back(text.substr(begin));
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && is_space(s.front())) s.remove_prefix(1);
    while (!s.empty() && is_space(s.back())) s.remove_suffix(1);
    return s;
}

std::string lower(std::string_view s) {
    std::string r(s);
    for (char& c : r)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return r;
}

bool starts_with(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }
bool ends_with(std::string_view s, std::string_view p) { return s.size() >= p.size() && s.substr(s.size() - p.size()) == p; }
bool contains(std::string_view s, std::string_view p) { return s.find(p) != std::string_view::npos; }

bool contains_word(std::string_view s, std::string_view w) {
    const auto letter = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
    for (std::size_t p = s.find(w); p != std::string_view::npos; p = s.find(w, p + 1))
        if ((p == 0 || !letter(s[p - 1])) && (p + w.size() >= s.size() || !letter(s[p + w.size()]))) return true;
    return false;
}

std::vector<std::string_view> fields(std::string_view line) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (is_space(line[i]) || line[i] == ',')) ++i;
        const std::size_t b = i;
        while (i < line.size() && !is_space(line[i]) && line[i] != ',') ++i;
        if (i > b) out.push_back(line.substr(b, i - b));
    }
    return out;
}

std::string replace_all(std::string s, std::string_view from, std::string_view to) {
    for (std::size_t p = 0; (p = s.find(from, p)) != std::string::npos; p += to.size()) s.replace(p, from.size(), to);
    return s;
}

bool to_number(std::string_view f, double& x) {
    char buffer[64];
    if (f.empty() || f.size() >= sizeof buffer) return false;
    // digits, signs, a point and an exponent only: no "nan", "inf" or hexadecimal numbers
    for (std::size_t i = 0; i < f.size(); ++i) {
        char c = f[i];
        if (c == 'd' || c == 'D' || c == 'E') c = 'e';
        if (!((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.' || c == 'e')) return false;
        buffer[i] = c;
    }
    buffer[f.size()] = '\0';
    char* end = nullptr;
    const double v = strtod_l(buffer, &end, c_locale());
    if (end == buffer) return false;
    if (*end != '\0') {
        // Fortran drops the letter of a three-digit exponent: 0.123-101
        if ((*end != '-' && *end != '+') || std::strpbrk(buffer, "e")) return false;
        char* rest = nullptr;
        const long e = std::strtol(end, &rest, 10);
        if (*rest != '\0') return false;
        x = v * std::pow(10.0, static_cast<double>(e));
        return std::isfinite(x);
    }
    x = v;
    return std::isfinite(v);
}

bool to_integer(std::string_view f, long& n) {
    char buffer[32];
    if (f.empty() || f.size() >= sizeof buffer) return false;
    std::memcpy(buffer, f.data(), f.size());
    buffer[f.size()] = '\0';
    char* end = nullptr;
    errno = 0;
    const long v = std::strtol(buffer, &end, 10);
    if (end == buffer || *end != '\0' || errno == ERANGE) return false;
    n = v;
    return true;
}

bool numbers(std::string_view line, std::vector<double>& out) {
    out.clear();
    for (const auto f : fields(line)) {
        double x;
        if (!to_number(f, x)) return false;
        out.push_back(x);
    }
    return true;
}

bool read_numbers(Lines& lines, std::size_t count, std::vector<double>& out) {
    const std::size_t target = out.size() + count;
    while (out.size() < target) {
        if (lines.end()) return false;
        for (const auto f : fields(lines.next())) {
            double x;
            if (out.size() == target || !to_number(f, x)) return false;
            out.push_back(x);
        }
    }
    return true;
}

std::string format(const char* f, ...) {
    const locale_t before = uselocale(c_locale());
    va_list args, again;
    va_start(args, f);
    va_copy(again, args);
    const int n = std::vsnprintf(nullptr, 0, f, args);
    va_end(args);
    std::string s(static_cast<std::size_t>(std::max(0, n)), '\0');
    if (n > 0) std::vsnprintf(s.data(), s.size() + 1, f, again);
    va_end(again);
    uselocale(before);
    return s;
}

void put_hundredths(std::string& out, long x) {
    if (x < 0) {
        out += '-';
        x = -x;
    }
    const long whole = x / 100, part = x % 100;
    if (whole > 0 || part == 0) out += std::to_string(whole);
    if (part == 0) return;
    out += '.';
    out += static_cast<char>('0' + part / 10);
    if (part % 10) out += static_cast<char>('0' + part % 10);
}

std::string pretty(double x, int decimals) {
    std::string s = format("%.*f", decimals, x);
    if (s[0] == '-') {
        // no minus sign before a rounded zero
        if (s.find_first_of("123456789") == std::string::npos) return s.substr(1);
        s.replace(0, 1, "\xE2\x88\x92");
    }
    return s;
}

}  // namespace psiview
