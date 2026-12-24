#include "psiview/export.h"

#include <stdexcept>

#include "psiview/ray.h"
#include "psiview/writers.h"

namespace psiview {

std::string export_picture(const Scene& scene, const PictureOptions& o, const Task* task) {
    Drawing d;
    if (o.ray || o.format == PictureFormat::png) {
        if (o.width < 1 || o.height < 1 || o.width > 32768 || o.height > 32768) throw std::invalid_argument("A picture has between 1 and 32768 pixels on each side.");
        Image im = trace_picture(scene, o.width, o.height, task);
        d.width = scene.view.width;
        d.height = scene.view.height;
        d.title = scene.title;
        if (o.format == PictureFormat::png) {
            add_overlay(d, scene);
            paint_over(im, d);
            return write_png(im, o.dots_per_inch);
        }
        Shape s;
        s.kind = Shape::Kind::picture;
        s.image = std::make_shared<Image>(std::move(im));
        d.shapes.push_back(std::move(s));
        add_overlay(d, scene);
    } else {
        d = draw_scene(scene, task, o.nodes);
    }
    check(task);
    return o.format == PictureFormat::svg ? write_svg(d, o.millimetres) : write_pdf(d, o.millimetres);
}

}  // namespace psiview
