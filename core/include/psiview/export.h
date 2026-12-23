// Pictures as files: PNG, PDF and SVG.
#pragma once

#include <string>

#include "psiview/vector.h"

namespace psiview {

enum class PictureFormat { png, pdf, svg };

struct PictureOptions {
    PictureFormat format = PictureFormat::png;
    bool ray = true;                    // follow the light. Without it a PDF or SVG is a drawing of areas and lines; a PNG needs it
    int width = 1600, height = 1200;    // of a ray-traced picture, in pixels
    double millimetres = 174;           // the width of a PDF or SVG
    double dots_per_inch = 300;         // of a PNG
    double nodes = kDrawingNodes;       // see draw_scene
};

// The content of the file. The labels are letters in a PDF or SVG, also over a ray-traced picture.
std::string export_picture(const Scene& scene, const PictureOptions& options, const Task* task = nullptr);

}  // namespace psiview
