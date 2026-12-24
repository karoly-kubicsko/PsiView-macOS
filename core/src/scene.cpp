#include "psiview/scene.h"

namespace psiview {

Scene freeze(const Viewer& viewer, double shape, bool transparent) {
    Viewer v = viewer;
    v.set_viewport(picture_view(v.viewport(), shape));
    v.update();
    Scene s;
    s.camera = v.camera();
    s.view = v.viewport();
    s.style = v.style();
    s.look = v.uniforms(s.view.width, s.view.height, true, 0, transparent);
    s.transparent = transparent;
    s.spheres = v.spheres();
    s.halos = v.halos();
    s.bars = v.cylinders();
    s.heads = v.vertices();
    s.sphere_atoms = v.sphere_atoms();
    s.bar_bonds = v.cylinder_bonds();
    s.surfaces = v.layers();
    if (v.slice_place()) {
        s.slice = v.slice();
        s.slice_style = v.slice_style();
        s.slice_place = v.slice_place();
        s.slice_image = v.slice_image();
    }
    s.labels = v.labels();
    s.lines = v.lines();
    if (const auto& d = v.document()) {
        s.title = d->title;
        for (std::size_t i = 0; i < d->atoms.size(); ++i) s.atom_names.push_back(d->atom_name(i));
        s.bonds = d->bonds;
    }
    return s;
}

}  // namespace psiview
