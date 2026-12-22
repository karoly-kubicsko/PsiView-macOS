// A few macros for the tests: a failed check is reported with its place and values, and the program goes on.
#pragma once

#include <cmath>
#include <cstdio>
#include <exception>
#include <fstream>
#include <functional>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace check {

struct Case {
    const char* name;
    std::function<void()> body;
};
inline std::vector<Case>& cases() {
    static std::vector<Case> list;
    return list;
}
inline int& failures() {
    static int n = 0;
    return n;
}
inline int& checks() {
    static int n = 0;
    return n;
}
struct Register {
    Register(const char* name, std::function<void()> body) { cases().push_back({name, std::move(body)}); }
};
template <class T>
std::string text(const T& x) {
    std::ostringstream s;
    s.precision(12);
    s << x;
    return s.str();
}
inline void report(bool good, const char* file, int line, const std::string& what) {
    ++checks();
    if (good) return;
    ++failures();
    std::printf("  %s:%d: %s\n", file, line, what.c_str());
}
inline std::string load(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace check

#define CHECK(x) check::report(static_cast<bool>(x), __FILE__, __LINE__, #x)
#define CHECK_EQ(a, b)                                                                                                    \
    do {                                                                                                                  \
        const auto& va = (a);                                                                                             \
        const auto& vb = (b);                                                                                             \
        check::report(va == vb, __FILE__, __LINE__, std::string(#a " is ") + check::text(va) + ", not " + check::text(vb)); \
    } while (0)
#define CHECK_NEAR(a, b, tolerance)                                                                                                       \
    do {                                                                                                                                  \
        const double va = (a), vb = (b);                                                                                                  \
        check::report(std::fabs(va - vb) <= (tolerance), __FILE__, __LINE__, std::string(#a " is ") + check::text(va) + ", not " + check::text(vb)); \
    } while (0)
// The exception type and a part of its message
#define CHECK_THROWS(expression, type, part)                                                                              \
    do {                                                                                                                  \
        std::string message = "nothing was thrown";                                                                       \
        bool good = false;                                                                                                \
        try {                                                                                                             \
            expression;                                                                                                   \
        } catch (const type& e) {                                                                                         \
            message = e.what();                                                                                           \
            good = message.find(part) != std::string::npos;                                                               \
        }                                                                                                                 \
        check::report(good, __FILE__, __LINE__, std::string(#expression ": ") + message);                                 \
    } while (0)

#define TEST(name)                                                \
    static void name();                                           \
    static const check::Register register_##name(#name, name);    \
    static void name()

#define TEST_MAIN TEST_MAIN_NAMED(main)
#define TEST_MAIN_NAMED(function)                                                                                         \
    int function() {                                                                                                        \
        for (const auto& c : check::cases()) {                                                                            \
            const int before = check::failures();                                                                         \
            try {                                                                                                         \
                c.body();                                                                                                 \
            } catch (const std::exception& e) {                                                                           \
                check::report(false, c.name, 0, std::string("unexpected exception: ") + e.what());                        \
            }                                                                                                             \
            std::printf("%s %s\n", check::failures() == before ? "passed" : "FAILED", c.name);                            \
        }                                                                                                                 \
        std::printf("%d checks, %d failed\n", check::checks(), check::failures());                                        \
        return check::failures() ? 1 : 0;                                                                                 \
    }
