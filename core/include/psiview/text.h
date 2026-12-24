// Text handling of the readers and writers. Numbers are read and written with a decimal point in every
// locale (strtod and printf follow the user's: "1.5" would be read as 1 where the decimal sign is a comma).
#pragma once

#include <cstdarg>
#include <string>
#include <string_view>
#include <vector>

namespace psiview {

// The lines of a text (LF, CRLF or CR) as views into it.
class Lines {
public:
    explicit Lines(std::string_view text);
    std::size_t count() const { return lines_.size(); }
    bool end() const { return at >= lines_.size(); }
    std::string_view operator[](std::size_t i) const { return i < lines_.size() ? lines_[i] : std::string_view{}; }
    std::string_view current() const { return (*this)[at]; }
    std::string_view next() { return (*this)[at++]; }
    std::string here() const { return "line " + std::to_string(at + 1); }
    std::size_t at = 0;

private:
    std::vector<std::string_view> lines_;
};

std::string_view trim(std::string_view s);
std::string lower(std::string_view s);
bool starts_with(std::string_view s, std::string_view prefix);
bool ends_with(std::string_view s, std::string_view suffix);
bool contains(std::string_view s, std::string_view part);
bool contains_word(std::string_view text_in_lower_case, std::string_view word);
// Without any field: a line of blanks (or commas).
inline bool blank(std::string_view s) { return s.find_first_not_of(" \t\r\n\f\v,") == std::string_view::npos; }
// Fields separated by blanks, tabs or commas.
std::vector<std::string_view> fields(std::string_view line);
std::string replace_all(std::string s, std::string_view from, std::string_view to);

// The whole field as a number (also with a Fortran exponent, 1.0D-3); false if it is not a finite one.
bool to_number(std::string_view field, double& x);
bool to_integer(std::string_view field, long& n);
// Every number of a line; false if a field is not one.
bool numbers(std::string_view line, std::vector<double>& out);
// Appends exactly `count` numbers that start on the current line and may run over several.
bool read_numbers(Lines& lines, std::size_t count, std::vector<double>& out);

// printf with a decimal point.
std::string format(const char* f, ...) __attribute__((format(printf, 1, 2)));
// So many hundredths as a decimal number, as short as it can be written: "12.5", "-.07". Fast, for drawings with many points.
void put_hundredths(std::string& out, long x);
// A number with a real minus sign, "−0.4931".
std::string pretty(double x, int decimals);

}  // namespace psiview
