// Finding the format of a file, and what all readers have in common.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#include "psiview/chemistry.h"
#include "psiview/elements.h"
#include "psiview/field.h"
#include "psiview/readers.h"
#include "psiview/text.h"

namespace psiview {

const std::vector<FormatInfo>& file_formats() {
    static const std::vector<FormatInfo> list = {
        {"ΨLab results", {"out", "json"}},
        {"Molden", {"molden", "input", "mold", "molf"}},
        {"Gaussian formatted checkpoint", {"fchk", "fch"}},
        {"Cube", {"cube", "cub"}},
        {"XYZ", {"xyz"}},
        {"Gaussian input", {"gjf", "com", "gau"}},
        {"Gaussian and ORCA output", {"log", "out", "txt"}},
        {"ΨLab and ORCA input", {"inp"}},
        {"Protein Data Bank", {"pdb", "ent"}},
        {"MDL Molfile", {"mol", "sdf", "sd"}},
        {"Tripos MOL2", {"mol2"}}};
    return list;
}

std::vector<std::string> file_extensions() {
    std::vector<std::string> out;
    for (const FormatInfo& f : file_formats())
        for (const char* e : f.extensions)
            if (std::find(out.begin(), out.end(), e) == out.end()) out.emplace_back(e);
    return out;
}

Document read_text(const std::string& content, const std::string& name) {
    if (trim(content).empty()) throw ReadError("The file is empty.");
    if (content.find('\0') != std::string::npos && std::memchr(content.data(), '\0', std::min<std::size_t>(content.size(), 4096)))
        throw ReadError("This is a binary file. ΨView opens text formats: for a Gaussian checkpoint file (.chk) run formchk, for an ORCA .gbw "
                        "file orca_2mkl with -molden.");
    const auto dot = name.rfind('.');
    const std::string ext = dot == std::string::npos ? "" : lower(name.substr(dot + 1));
    const std::string_view head = std::string_view(content).substr(0, 20000);
    const std::string low = lower(head);
    const auto make = [&]() -> Document {
        // what the content says plainly comes first: extensions such as .out and .input are used by many programs
        if (contains(low, "[molden format]") || (contains(low, "[atoms]") && (contains(low, "[gto]") || ext == "molden"))) return read_molden(content);
        if (contains(content, "@@PSILAB-ARCHIVE-BEGIN") || (trim(head).front() == '{')) return read_psilab(content);
        if (contains(head, "* O   R   C   A *") || contains(head, "O   R   C   A")) return read_orca_output(content);
        if (contains(head, "Entering Gaussian System") || contains(head, "Gaussian, Inc.") || contains(head, "Cite this work as:")) return read_gaussian_log(content);
        if (contains(head, "@<TRIPOS>")) return read_mol2(content);
        if (contains(head, "ΨLab") && ext == "out") return read_psilab(content);
        if (ext == "xyz") return read_xyz(content);
        if (ext == "gjf" || ext == "com" || ext == "gau") return read_gaussian_input(content);
        if (ext == "inp") return read_orca_input(content);
        if (ext == "pdb" || ext == "ent") return read_pdb(content);
        if (ext == "mol" || ext == "sdf" || ext == "sd") return read_mol(content);
        if (ext == "mol2") return read_mol2(content);
        if (ext == "molden" || ext == "mold" || ext == "molf") return read_molden(content);
        if (ext == "fchk" || ext == "fch") return read_fchk(content);
        if (ext == "cube" || ext == "cub") return read_cube(content);
        // no extension that decides: by the look of the content
        const Lines L(head);
        std::size_t k = 0;
        while (k < L.count() && blank(L[k])) ++k;
        const auto first = fields(L[k]);
        long n;
        if (first.size() == 1 && to_integer(first[0], n)) return read_xyz(content);
        if (contains(head, "Atomic numbers") && contains(head, "Number of electrons")) return read_fchk(content);
        if (contains(head, "\nHETATM") || contains(head, "\nATOM  ") || starts_with(head, "HEADER") || starts_with(head, "ATOM  ") || starts_with(head, "HETATM")) return read_pdb(content);
        if (contains(head, "V2000") || contains(head, "V3000")) return read_mol(content);
        const std::string_view start = trim(L[k]);
        if (!start.empty() && (start[0] == '%' || start[0] == '#') && !contains(low, "* xyz")) return read_gaussian_input(content);
        if (contains(low, "* xyz") || contains(low, "*xyz") || contains(low, "%coords")) return read_orca_input(content);
        if (contains(content, "Standard orientation:") || contains(content, "Input orientation:")) return read_gaussian_log(content);
        if (contains(content, "CARTESIAN COORDINATES (ANGSTROEM)")) return read_orca_output(content);
        if (ext == "out" || ext == "log" || ext == "txt")
            throw ReadError("This output file is of no program ΨView knows (ΨLab, Gaussian, ORCA).");
        throw ReadError("ΨView does not know this kind of file" + (ext.empty() ? std::string{} : " (." + ext + ")") + ".");
    };
    Document d = make();
    const auto slash = name.find_last_of("/\\");
    d.name = slash == std::string::npos ? name : name.substr(slash + 1);
    finish_document(d);
    return d;
}

Document read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw ReadError("The file cannot be opened.");
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size < 0) throw ReadError("This is not a file.");
    if (size > static_cast<std::streamoff>(3) * 1024 * 1024 * 1024) throw ReadError("The file is larger than 3 GB.");
    in.seekg(0);
    std::string content(static_cast<std::size_t>(size), '\0');
    in.read(content.data(), size);
    if (in.gcount() != size) throw ReadError("The file cannot be read.");
    return read_text(content, path);
}

double orthonormality_error(const BasisSet& basis, const std::vector<std::vector<double>>& orbitals, std::size_t limit) {
    const std::size_t n = static_cast<std::size_t>(basis.size), m = std::min(limit, orbitals.size());
    if (n == 0 || m == 0) return 0;
    const std::vector<double> S = overlap_matrix(basis);
    std::vector<double> SC(n * m);
    parallel_for(n, 16, [&](std::size_t b, std::size_t e) {
        for (std::size_t mu = b; mu < e; ++mu)
            for (std::size_t i = 0; i < m; ++i) {
                double s = 0;
                for (std::size_t nu = 0; nu < n; ++nu) s += S[mu * n + nu] * orbitals[i][nu];
                SC[mu * m + i] = s;
            }
    });
    double worst = 0;
    for (std::size_t i = 0; i < m; ++i)
        for (std::size_t j = 0; j <= i; ++j) {
            double s = i == j ? -1 : 0;
            for (std::size_t mu = 0; mu < n; ++mu) s += orbitals[j][mu] * SC[mu * m + i];
            worst = std::max(worst, std::isfinite(s) ? std::fabs(s) : 1e300);
        }
    return worst;
}

void finish_document(Document& d) {
    if (d.atoms.empty() && d.volumes.empty()) throw ReadError("The file contains no atoms.");
    if (d.positions.size() != d.atoms.size()) throw ReadError("The file is damaged: an atom has no position.");
    for (const Vec3& p : d.positions)
        if (!finite(p) || length(p) > 1e7) throw ReadError("The file is damaged: an atom has no sensible position.");
    // frames that do not fit cannot be shown
    for (Sequence& s : d.sequences)
        s.frames.erase(std::remove_if(s.frames.begin(), s.frames.end(),
                                      [&](const Frame& f) {
                                          return f.positions.size() != d.atoms.size() ||
                                                 !std::all_of(f.positions.begin(), f.positions.end(), [](const Vec3& p) { return finite(p); });
                                      }),
                       s.frames.end());
    d.sequences.erase(std::remove_if(d.sequences.begin(), d.sequences.end(), [](const Sequence& s) { return s.frames.size() < 2; }), d.sequences.end());
    if (!d.bonds_in_file) {
        // of a sequence the bonds of every geometry would flicker: those of the molecule are kept throughout
        d.bonds = find_bonds(d.atoms, d.positions);
        if (d.atoms.size() <= 5000) find_bond_orders(d.atoms, d.positions, d.bonds);
    }
    for (OrbitalSet& s : d.orbitals.sets) {
        for (Orbital& o : s.orbitals)
            if (std::fabs(o.occupation) < 1e-12) o.occupation = 0;
        label_frontier(s);
    }
    // the density needs every occupied orbital: their electrons must be those of the molecule
    if (!d.orbitals.empty() && d.orbitals.sets[0].hydrogenic.empty()) {
        double electrons = -d.charge;
        for (std::size_t i = 0; i < d.atoms.size(); ++i) electrons += d.nuclear_charge(i);
        double canonical = 0;
        for (const OrbitalSet& s : d.orbitals.sets)
            if (!s.natural)
                for (const Orbital& o : s.orbitals) canonical += o.occupation;
        for (OrbitalSet& s : d.orbitals.sets) {
            double n = 0;
            for (const Orbital& o : s.orbitals) n += o.occupation;
            s.complete = (s.natural ? n : canonical) > 0 && (!d.has_charge || std::fabs((s.natural ? n : canonical) - electrons) < 0.02 * std::max(1.0, electrons));
        }
    }
    d.title = std::string(trim(d.title));
    // titles that say nothing
    const std::string t = lower(d.title);
    if (t == "title" || t == "title card required" || t == "molden format" || t == "untitled" || t == "no title" || t == "none" || t == "unnamed" || t == "generated with openbabel") d.title.clear();
    if (d.title.empty()) d.title = d.formula();
    if (d.title.empty()) d.title = d.name;
}

Document hydrogen_document(int Z, int shells) {
    static const char letters[] = "spdfghi";
    static const char* const p[] = {"y", "z", "x"};
    static const char* const dd[] = {"xy", "yz", "z²", "xz", "x²−y²"};
    Z = std::max(1, std::min(Z, kElements));
    shells = std::max(1, std::min(shells, kMaxL + 1));
    Document doc;
    doc.format = "Analytic solution";
    doc.program = "ΨView";
    doc.atoms.push_back({Z, {}, kNone});
    doc.positions.push_back({});
    doc.charge = Z - 1;
    doc.multiplicity = 2;
    doc.has_charge = true;
    std::string ion = element_symbol(Z);
    if (Z > 1) ion += Z == 2 ? "⁺" : plain_title("$^{" + std::to_string(Z - 1) + "+}$");
    doc.title = Z == 1 ? "Hydrogen atom" : ion;
    doc.name = doc.title;
    doc.level = "exact";
    doc.properties.emplace_back("Hamiltonian", "−½∇² − " + (Z == 1 ? std::string("1") : std::to_string(Z)) + "/r");
    doc.properties.emplace_back("Energies", "−Z²/2n² Eₕ");
    OrbitalSet set;
    set.title = "Hydrogen-like orbitals";
    set.note = "The real eigenfunctions ψₙₗₘ = Rₙₗ(r) Sₗₘ(θ, φ) of one electron in the field of a fixed nucleus.";
    set.complete = false;
    for (int n = 1; n <= shells; ++n)
        for (int l = 0; l < n; ++l)
            for (int m = l == 1 ? 1 : -l; l == 1 ? m >= -1 : m <= l; l == 1 ? --m : ++m) {   // p: x, z, y
                Orbital o;
                o.number = static_cast<int>(set.orbitals.size()) + 1;
                o.energy = HydrogenicField::energy(n, Z);
                o.occupation = n == 1 ? 1 : 0;
                o.label = std::to_string(n) + letters[l];
                if (l == 1) o.label += std::string(" ") + p[m + 1];
                else if (l == 2) o.label += std::string(" ") + dd[m + 2];
                else if (l > 2) o.label += " m = " + pretty(m, 0);
                set.orbitals.push_back(o);
                set.hydrogenic.push_back({n, l, m});
            }
    doc.orbitals.nuclear_charge = Z;
    doc.orbitals.sets.push_back(std::move(set));
    return doc;
}

}  // namespace psiview
