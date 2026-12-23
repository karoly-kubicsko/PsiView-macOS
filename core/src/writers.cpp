#include "psiview/writers.h"

#include "psiview/slice.h"
#include "psiview/text.h"

namespace psiview {

namespace {

void put_geometry(std::string& out, const Document& d, const std::vector<Vec3>& p, std::string comment) {
    for (char& c : comment)
        if (c == '\n' || c == '\r') c = ' ';
    std::size_t n = 0;
    for (const Atom& a : d.atoms) n += a.Z > 0;
    out += std::to_string(n) + "\n" + comment + "\n";
    for (std::size_t i = 0; i < d.atoms.size(); ++i) {
        if (d.atoms[i].Z == 0) continue;   // dummy atoms
        const Vec3 r = p[i] * kBohrInAngstrom;
        out += format("%-2s %15.8f %15.8f %15.8f\n", element_symbol(d.atoms[i].Z), r.x, r.y, r.z);
    }
}

}  // namespace

std::string write_xyz(const Document& d, const std::vector<Vec3>& p, const std::string& comment) {
    std::string out;
    put_geometry(out, d, p, comment);
    return out;
}

std::string write_xyz(const Document& d, const Sequence& s) {
    std::string out;
    for (const Frame& f : s.frames)
        put_geometry(out, d, f.positions, d.title + ", " + f.label + (has(f.energy) ? format(", E = %.10f", f.energy) : ""));
    return out;
}

std::string write_cube(const Document& d, const std::vector<Vec3>& p, const Grid& g, const std::vector<float>& v, const std::string& title, int orbital) {
    std::string out = d.title + "\n" + title + "\n";
    const long atoms = static_cast<long>(d.atoms.size());
    out += format("%5ld%12.6f%12.6f%12.6f\n", orbital > 0 ? -atoms : atoms, g.origin.x, g.origin.y, g.origin.z);
    for (std::size_t k = 0; k < 3; ++k) out += format("%5d%12.6f%12.6f%12.6f\n", g.n[k], g.axes[k].x, g.axes[k].y, g.axes[k].z);
    for (std::size_t i = 0; i < d.atoms.size(); ++i)
        out += format("%5d%12.6f%12.6f%12.6f%12.6f\n", d.atoms[i].Z, d.nuclear_charge(i), p[i].x, p[i].y, p[i].z);
    if (orbital > 0) out += format("%5d%5d\n", 1, orbital);
    // x outermost, z innermost, six values in a line
    for (int i = 0; i < g.n[0]; ++i)
        for (int j = 0; j < g.n[1]; ++j)
            for (int k = 0; k < g.n[2]; ++k) {
                out += format("%13.5E", static_cast<double>(v[g.index(i, j, k)]));
                if (k % 6 == 5 || k == g.n[2] - 1) out += '\n';
            }
    return out;
}

std::string write_obj(const std::vector<NamedMesh>& meshes, double paint_range) {
    std::string out = "# Isosurfaces written by PsiView: lengths in angstrom, a colour (red green blue) after every vertex\n";
    std::size_t first = 1;
    for (const NamedMesh& m : meshes) {
        if (!m.mesh || m.mesh->empty()) continue;
        out += "o " + m.name + "\n";
        const auto &p = m.mesh->positions, &n = m.mesh->normals;
        const bool painted = paint_range > 0 && m.mesh->values.size() == m.mesh->vertex_count();
        for (std::size_t i = 0; i < p.size(); i += 3) {
            const Colour c = painted ? potential_colour(static_cast<double>(m.mesh->values[i / 3]) / paint_range) : m.colour;
            out += format("v %.6f %.6f %.6f %.4f %.4f %.4f\n", static_cast<double>(p[i]) * kBohrInAngstrom, static_cast<double>(p[i + 1]) * kBohrInAngstrom, static_cast<double>(p[i + 2]) * kBohrInAngstrom,
                          static_cast<double>(c.r), static_cast<double>(c.g), static_cast<double>(c.b));
        }
        for (std::size_t i = 0; i < n.size(); i += 3)
            out += format("vn %.4f %.4f %.4f\n", static_cast<double>(n[i]), static_cast<double>(n[i + 1]), static_cast<double>(n[i + 2]));
        for (std::size_t t = 0; t < m.mesh->triangles.size(); t += 3) {
            const std::size_t a = m.mesh->triangles[t] + first, b = m.mesh->triangles[t + 1] + first, c = m.mesh->triangles[t + 2] + first;
            out += format("f %zu//%zu %zu//%zu %zu//%zu\n", a, a, b, b, c, c);
        }
        first += m.mesh->vertex_count();
    }
    return out;
}

}  // namespace psiview
