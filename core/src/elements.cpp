#include "psiview/elements.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace psiview {

namespace {

struct Element {
    const char* symbol;
    const char* name;
    double covalent;  // Å
    double mass;      // u
    unsigned colour;  // Jmol, 0xRRGGBB
};

constexpr std::array<Element, kElements + 1> kTable{{
    {"X", "", 0.50, 0.0, 0x8C93AD},
    {"H", "hydrogen", 0.32, 1.008, 0xFFFFFF},
    {"He", "helium", 0.46, 4.002602, 0xD9FFFF},
    {"Li", "lithium", 1.33, 6.94, 0xCC80FF},
    {"Be", "beryllium", 1.02, 9.0121831, 0xC2FF00},
    {"B", "boron", 0.85, 10.81, 0xFFB5B5},
    {"C", "carbon", 0.75, 12.011, 0x909090},
    {"N", "nitrogen", 0.71, 14.007, 0x3050F8},
    {"O", "oxygen", 0.63, 15.999, 0xFF0D0D},
    {"F", "fluorine", 0.64, 18.998403163, 0x90E050},
    {"Ne", "neon", 0.67, 20.1797, 0xB3E3F5},
    {"Na", "sodium", 1.55, 22.98976928, 0xAB5CF2},
    {"Mg", "magnesium", 1.39, 24.305, 0x8AFF00},
    {"Al", "aluminium", 1.26, 26.9815384, 0xBFA6A6},
    {"Si", "silicon", 1.16, 28.085, 0xF0C8A0},
    {"P", "phosphorus", 1.11, 30.973761998, 0xFF8000},
    {"S", "sulfur", 1.03, 32.06, 0xFFFF30},
    {"Cl", "chlorine", 0.99, 35.45, 0x1FF01F},
    {"Ar", "argon", 0.96, 39.95, 0x80D1E3},
    {"K", "potassium", 1.96, 39.0983, 0x8F40D4},
    {"Ca", "calcium", 1.71, 40.078, 0x3DFF00},
    {"Sc", "scandium", 1.48, 44.955907, 0xE6E6E6},
    {"Ti", "titanium", 1.36, 47.867, 0xBFC2C7},
    {"V", "vanadium", 1.34, 50.9415, 0xA6A6AB},
    {"Cr", "chromium", 1.22, 51.9961, 0x8A99C7},
    {"Mn", "manganese", 1.19, 54.938043, 0x9C7AC7},
    {"Fe", "iron", 1.16, 55.845, 0xE06633},
    {"Co", "cobalt", 1.11, 58.933194, 0xF090A0},
    {"Ni", "nickel", 1.10, 58.6934, 0x50D050},
    {"Cu", "copper", 1.12, 63.546, 0xC88033},
    {"Zn", "zinc", 1.18, 65.38, 0x7D80B0},
    {"Ga", "gallium", 1.24, 69.723, 0xC28F8F},
    {"Ge", "germanium", 1.21, 72.630, 0x668F8F},
    {"As", "arsenic", 1.21, 74.921595, 0xBD80E3},
    {"Se", "selenium", 1.16, 78.971, 0xFFA100},
    {"Br", "bromine", 1.14, 79.904, 0xA62929},
    {"Kr", "krypton", 1.17, 83.798, 0x5CB8D1},
    {"Rb", "rubidium", 2.20, 85.4678, 0x702EB0},
    {"Sr", "strontium", 1.95, 87.62, 0x00FF00},
    {"Y", "yttrium", 1.90, 88.905838, 0x94FFFF},
    {"Zr", "zirconium", 1.75, 91.224, 0x94E0E0},
    {"Nb", "niobium", 1.64, 92.90637, 0x73C2C9},
    {"Mo", "molybdenum", 1.54, 95.95, 0x54B5B5},
    {"Tc", "technetium", 1.47, 97, 0x3B9E9E},
    {"Ru", "ruthenium", 1.46, 101.07, 0x248F8F},
    {"Rh", "rhodium", 1.42, 102.90549, 0x0A7D8C},
    {"Pd", "palladium", 1.39, 106.42, 0x006985},
    {"Ag", "silver", 1.45, 107.8682, 0xC0C0C0},
    {"Cd", "cadmium", 1.44, 112.414, 0xFFD98F},
    {"In", "indium", 1.42, 114.818, 0xA67573},
    {"Sn", "tin", 1.39, 118.710, 0x668080},
    {"Sb", "antimony", 1.39, 121.760, 0x9E63B5},
    {"Te", "tellurium", 1.38, 127.60, 0xD47A00},
    {"I", "iodine", 1.39, 126.90447, 0x940094},
    {"Xe", "xenon", 1.40, 131.293, 0x429EB0},
    {"Cs", "caesium", 2.44, 132.90545196, 0x57178F},
    {"Ba", "barium", 2.15, 137.327, 0x00C900},
    {"La", "lanthanum", 2.07, 138.90547, 0x70D4FF},
    {"Ce", "cerium", 2.04, 140.116, 0xFFFFC7},
    {"Pr", "praseodymium", 2.03, 140.90766, 0xD9FFC7},
    {"Nd", "neodymium", 2.01, 144.242, 0xC7FFC7},
    {"Pm", "promethium", 1.99, 145, 0xA3FFC7},
    {"Sm", "samarium", 1.98, 150.36, 0x8FFFC7},
    {"Eu", "europium", 1.98, 151.964, 0x61FFC7},
    {"Gd", "gadolinium", 1.96, 157.25, 0x45FFC7},
    {"Tb", "terbium", 1.94, 158.925354, 0x30FFC7},
    {"Dy", "dysprosium", 1.92, 162.500, 0x1FFFC7},
    {"Ho", "holmium", 1.92, 164.930329, 0x00FF9C},
    {"Er", "erbium", 1.89, 167.259, 0x00E675},
    {"Tm", "thulium", 1.90, 168.934219, 0x00D452},
    {"Yb", "ytterbium", 1.87, 173.045, 0x00BF38},
    {"Lu", "lutetium", 1.87, 174.9668, 0x00AB24},
    {"Hf", "hafnium", 1.75, 178.486, 0x4DC2FF},
    {"Ta", "tantalum", 1.70, 180.94788, 0x4DA6FF},
    {"W", "tungsten", 1.62, 183.84, 0x2194D6},
    {"Re", "rhenium", 1.51, 186.207, 0x267DAB},
    {"Os", "osmium", 1.44, 190.23, 0x266696},
    {"Ir", "iridium", 1.41, 192.217, 0x175487},
    {"Pt", "platinum", 1.36, 195.084, 0xD0D0E0},
    {"Au", "gold", 1.36, 196.966570, 0xFFD123},
    {"Hg", "mercury", 1.32, 200.592, 0xB8B8D0},
    {"Tl", "thallium", 1.45, 204.38, 0xA6544D},
    {"Pb", "lead", 1.46, 207.2, 0x575961},
    {"Bi", "bismuth", 1.48, 208.98040, 0x9E4FB5},
    {"Po", "polonium", 1.40, 209, 0xAB5C00},
    {"At", "astatine", 1.50, 210, 0x754F45},
    {"Rn", "radon", 1.50, 222, 0x428296},
    {"Fr", "francium", 2.60, 223, 0x420066},
    {"Ra", "radium", 2.21, 226, 0x007D00},
    {"Ac", "actinium", 2.15, 227, 0x70ABFA},
    {"Th", "thorium", 2.06, 232.0377, 0x00BAFF},
    {"Pa", "protactinium", 2.00, 231.03588, 0x00A1FF},
    {"U", "uranium", 1.96, 238.02891, 0x008FFF},
    {"Np", "neptunium", 1.90, 237, 0x0080FF},
    {"Pu", "plutonium", 1.87, 244, 0x006BFF},
    {"Am", "americium", 1.80, 243, 0x545CF2},
    {"Cm", "curium", 1.69, 247, 0x785CE3},
    {"Bk", "berkelium", 1.50, 247, 0x8A4FE3},
    {"Cf", "californium", 1.50, 251, 0xA136D4},
    {"Es", "einsteinium", 1.50, 252, 0xB31FD4},
    {"Fm", "fermium", 1.50, 257, 0xB31FBA},
    {"Md", "mendelevium", 1.50, 258, 0xB30DA6},
    {"No", "nobelium", 1.50, 259, 0xBD0D87},
    {"Lr", "lawrencium", 1.50, 262, 0xC70066},
    {"Rf", "rutherfordium", 1.50, 267, 0xCC0059},
    {"Db", "dubnium", 1.50, 270, 0xD1004F},
    {"Sg", "seaborgium", 1.50, 269, 0xD90045},
    {"Bh", "bohrium", 1.50, 270, 0xE00038},
    {"Hs", "hassium", 1.50, 270, 0xE6002E},
    {"Mt", "meitnerium", 1.50, 278, 0xEB0026},
    {"Ds", "darmstadtium", 1.50, 281, 0x8C93AD},
    {"Rg", "roentgenium", 1.50, 281, 0x8C93AD},
    {"Cn", "copernicium", 1.50, 285, 0x8C93AD},
    {"Nh", "nihonium", 1.50, 286, 0x8C93AD},
    {"Fl", "flerovium", 1.50, 289, 0x8C93AD},
    {"Mc", "moscovium", 1.50, 289, 0x8C93AD},
    {"Lv", "livermorium", 1.50, 293, 0x8C93AD},
    {"Ts", "tennessine", 1.50, 293, 0x8C93AD},
    {"Og", "oganesson", 1.50, 294, 0x8C93AD},
}};

bool in_table(int Z) { return Z >= 1 && Z <= kElements; }

}  // namespace

const char* element_symbol(int Z) { return kTable[static_cast<std::size_t>(in_table(Z) ? Z : 0)].symbol; }
const char* element_name(int Z) { return kTable[static_cast<std::size_t>(in_table(Z) ? Z : 0)].name; }
double covalent_radius(int Z) { return kTable[static_cast<std::size_t>(in_table(Z) ? Z : 0)].covalent; }
double atomic_mass(int Z) { return kTable[static_cast<std::size_t>(in_table(Z) ? Z : 0)].mass; }

int atomic_number(std::string_view symbol) {
    if (symbol.empty() || symbol.size() > 2) return 0;
    const auto up = [](char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); };
    const auto low = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    const std::string s = symbol.size() == 1 ? std::string{up(symbol[0])} : std::string{up(symbol[0]), low(symbol[1])};
    if (s == "D" || s == "T") return 1;
    for (int Z = 1; Z <= kElements; ++Z)
        if (s == kTable[static_cast<std::size_t>(Z)].symbol) return Z;
    return 0;
}

double van_der_waals_radius(int Z) {
    switch (Z) {
        case 1: return 1.20;
        case 2: return 1.40;
        case 3: return 1.82;
        case 4: return 1.53;
        case 5: return 1.92;
        case 6: return 1.70;
        case 7: return 1.55;
        case 8: return 1.52;
        case 9: return 1.47;
        case 10: return 1.54;
        case 11: return 2.27;
        case 12: return 1.73;
        case 13: return 1.84;
        case 14: return 2.10;
        case 15: return 1.80;
        case 16: return 1.80;
        case 17: return 1.75;
        case 18: return 1.88;
        case 19: return 2.75;
        case 20: return 2.31;
        case 28: return 1.63;
        case 29: return 1.40;
        case 30: return 1.39;
        case 31: return 1.87;
        case 32: return 2.11;
        case 33: return 1.85;
        case 34: return 1.90;
        case 35: return 1.85;
        case 36: return 2.02;
        case 37: return 3.03;
        case 38: return 2.49;
        case 46: return 1.63;
        case 47: return 1.72;
        case 48: return 1.58;
        case 49: return 1.93;
        case 50: return 2.17;
        case 51: return 2.06;
        case 52: return 2.06;
        case 53: return 1.98;
        case 54: return 2.16;
        case 55: return 3.43;
        case 56: return 2.68;
        case 78: return 1.75;
        case 79: return 1.66;
        case 80: return 1.55;
        case 81: return 1.96;
        case 82: return 2.02;
        case 83: return 2.07;
        case 84: return 1.97;
        case 85: return 2.02;
        case 86: return 2.20;
        case 87: return 3.48;
        case 88: return 2.83;
        case 92: return 1.86;
        default: return Z == 0 ? 0.8 : std::max(2.00, 1.3 * covalent_radius(Z));
    }
}

Colour element_colour(int Z) {
    // The shades ΨLab chose for the common elements (softer than Jmol's); the other elements as Jmol.
    switch (Z) {
        case 1: return {0.93f, 0.93f, 0.93f};
        case 2: return {0.75f, 0.95f, 1.0f};
        case 3: return {0.75f, 0.45f, 1.0f};
        case 6: return {0.45f, 0.45f, 0.45f};
        case 7: return {0.19f, 0.31f, 0.97f};
        case 8: return {0.92f, 0.16f, 0.12f};
        case 16: return {0.95f, 0.85f, 0.19f};
        default: break;
    }
    const unsigned c = kTable[static_cast<std::size_t>(in_table(Z) ? Z : 0)].colour;
    return {static_cast<float>((c >> 16) & 255) / 255.0f, static_cast<float>((c >> 8) & 255) / 255.0f,
            static_cast<float>(c & 255) / 255.0f};
}

double light_from_srgb(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
double srgb_from_light(double c) { return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1 / 2.4) - 0.055; }

}  // namespace psiview
