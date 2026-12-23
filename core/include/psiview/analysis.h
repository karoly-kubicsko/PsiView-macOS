// The fields a document offers: its orbitals, the densities they add up to, the potential, its volumes.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "psiview/document.h"
#include "psiview/surface.h"

namespace psiview {

enum class FieldKind { orbital = 0, density = 1, spin = 2, potential = 3, volume = 4 };

struct FieldChoice {
    FieldKind kind = FieldKind::orbital;
    int a = 0;        // orbital: the set; density, potential: the set they are made from (-1: the canonical orbitals); volume: its number
    int b = 0;        // orbital: its place in the set
};
inline bool operator==(const FieldChoice& x, const FieldChoice& y) { return x.kind == y.kind && x.a == y.a && x.b == y.b; }

struct DerivedField {
    FieldChoice choice;
    std::string title;
};
// Densities, spin density and potential, where the orbitals of the file allow them.
std::vector<DerivedField> derived_fields(const Document& d);

std::unique_ptr<Field> make_field(const Document& d, const FieldChoice& c);
std::string field_title(const Document& d, const FieldChoice& c);

// A field with its survey: what a window needs to draw it at any isovalue.
struct SampledField {
    SampledField(std::shared_ptr<const Document> d, const FieldChoice& c, const Task* task = nullptr);
    std::shared_ptr<const Document> document;
    FieldChoice choice;
    std::unique_ptr<Field> field;
    Survey survey;
    // The isovalue it is first drawn at: 0.05 for an orbital (ΨLab) unless that shows too little of it, 0.002 for an electron
    // density (the van der Waals surface).
    double default_level() const;
};

// What a surface shows, in a sentence or two: the orbital with its energy, what the surface encloses. `drawn` is the field
// whose isosurface it is (for a potential the density it is painted on), `surface` may be missing.
std::string surface_note(const SampledField& drawn, const FieldChoice& shown, double level, const Surface* surface);

}  // namespace psiview
