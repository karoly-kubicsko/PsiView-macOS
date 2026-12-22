// Reading files. The format is found from the name and, where that does not decide, from the content.
#pragma once

#include <stdexcept>
#include <string>
#include <vector>

#include "psiview/document.h"

namespace psiview {

// A file that cannot be shown; the message says why, for the user.
struct ReadError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct FormatInfo {
    const char* name;                       // "Molden"
    std::vector<const char*> extensions;    // {"molden", "molf"}
};
const std::vector<FormatInfo>& file_formats();
// Every extension ΨView opens, for the file dialogs.
std::vector<std::string> file_extensions();

Document read_file(const std::string& path);
Document read_text(const std::string& content, const std::string& name);

// The readers of the formats
Document read_xyz(const std::string& text);
Document read_gaussian_input(const std::string& text);
Document read_orca_input(const std::string& text);        // also ΨLab's .inp with "* xyz" coordinates
Document read_pdb(const std::string& text);
Document read_mol(const std::string& text);               // MOL and SDF, V2000 and V3000
Document read_mol2(const std::string& text);
Document read_molden(const std::string& text);
Document read_fchk(const std::string& text);
Document read_cube(const std::string& text);
Document read_psilab(const std::string& text);            // output files with an archive, JSON exports
Document read_gaussian_log(const std::string& text);
Document read_orca_output(const std::string& text);

// What the readers leave to do: bonds, bond orders, frontier labels, titles, and checks. Throws ReadError if
// there is nothing to show.
void finish_document(Document& d);

// The largest deviation of <psi_i|psi_j> from delta_ij among (at most `limit`) orbitals of a set: zero if the
// reader understood the basis functions of the file as the program meant them.
double orthonormality_error(const BasisSet& basis, const std::vector<std::vector<double>>& orbitals, std::size_t limit = 60);

// Reorders and scales the functions of the shells of a file (`order[k]`: the place in ΨView's shell of its k-th
// function, `sign`), for the coefficients of all orbitals.
struct FunctionOrder {
    std::vector<int> place;
    std::vector<double> factor;
};
// The order in Molden files and Gaussian's formatted checkpoint files: 0, +1, -1, +2, -2, ... for solid harmonics;
// xx, yy, zz, xy, xz, yz, ... for Cartesian functions. `gaussian`: g and higher Cartesian functions as Gaussian
// orders them.
FunctionOrder molden_order(int l, bool pure, bool gaussian = false);

// An example that needs no file: every real orbital of the hydrogen-like atom up to shell `shells`.
Document hydrogen_document(int Z, int shells = 6);

}  // namespace psiview
