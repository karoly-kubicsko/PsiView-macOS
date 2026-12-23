// What can be asked for on the command line: the files to open, how to show them, a picture without a window.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "psiview/analysis.h"
#include "psiview/viewer.h"

struct Options {
    std::vector<std::string> files;
    std::string picture;               // the PNG, PDF or SVG file to write; empty: a window
    int width = 1600, height = 1200;
    bool transparent = false;
    bool ray = false;                  // follow the light instead of drawing with the graphics card, or with areas and lines
    double centimetres = 0;            // the width of a PDF or SVG; 0: the usual one

    std::string show;                  // "HOMO", "LUMO+1", "5", "density", "spin", "potential", "none"
    std::string set;                   // "alpha", "beta", "natural" or a number from 1
    double isovalue = 0;               // 0: chosen by ΨView
    int slice = 0;                     // 1 ... 3
    int mode = 0, frame = 0;           // from 1
    std::string view;                  // "x", "y", "z", "-x", ...
    double turn = 0, tilt = 0;         // degrees
    double zoom = 1;
    std::string appearance;            // "light", "dark"
    psiview::Style style;              // the usual one with the options
    std::vector<std::function<void(psiview::Style&)>> style_changes;   // the options alone, for the settings of the user

    bool help = false, version = false;
    std::string error;
};

Options read_command_line(int argc, char** argv);
extern const char* const kUsage;

// The field that "HOMO", "density", ... stands for in a document.
std::optional<psiview::FieldChoice> find_field(const psiview::Document& d, const std::string& name, const std::string& set);

// Writes the picture without a window; the exit status.
int make_picture(const Options& o);

// Throws std::runtime_error if it cannot be written.
void write_file(const std::string& content, const std::string& path);
