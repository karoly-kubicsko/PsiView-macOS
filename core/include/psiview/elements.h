// The elements: symbols, radii and colours (the tables of ΨLab, completed for all 118 elements).
#pragma once

#include <string>
#include <string_view>

namespace psiview {

constexpr int kElements = 118;

struct Colour {
    float r = 0, g = 0, b = 0;
};
inline bool operator==(const Colour& a, const Colour& b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
// Between sRGB and linear light, both from 0 to 1.
double light_from_srgb(double c);
double srgb_from_light(double c);

// "H" ... "Og"; "X" for Z = 0 (a dummy or ghost atom) and beyond the table.
const char* element_symbol(int Z);
// "hydrogen" ... "oganesson"; "" for Z = 0.
const char* element_name(int Z);
// The atomic number of a symbol in any case; deuterium and tritium are hydrogen; 0 if unknown.
int atomic_number(std::string_view symbol);
// Radius of a single covalent bond in ångström: Pyykkö and Atsumi (2009) to Kr, then Cordero et al.
// (2008), as in ΨLab.
double covalent_radius(int Z);
// Van der Waals radius in ångström: Bondi (1964), Mantina et al. (2009) for the main-group elements Bondi
// left out; for the elements of neither 2.0 as in ΨLab, but at least 1.3 times the covalent radius.
double van_der_waals_radius(int Z);
// Standard atomic mass (u); the mass number of the longest-lived isotope for elements without one.
double atomic_mass(int Z);
// The CPK colour in sRGB: ΨLab's shades, Jmol's for the elements ΨLab draws in one grey.
Colour element_colour(int Z);

}  // namespace psiview
