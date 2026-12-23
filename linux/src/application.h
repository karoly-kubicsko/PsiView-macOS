// What the windows share: the settings, the examples, the look.
#pragma once

#include <adwaita.h>

#include <string>
#include <vector>

#include "command_line.h"
#include "psiview/viewer.h"

struct Example {
    std::string file, title, about, show;
};

class Application {
public:
    Application();
    ~Application();
    int run(int argc, char** argv, const Options& options);

    AdwApplication* gtk() const { return app_; }
    const std::vector<Example>& examples() const { return examples_; }
    std::string example_path(const Example& e) const { return examples_folder_ + "/" + e.file; }

    // The settings, kept in ~/.config/psiview/settings.ini
    psiview::Style style;
    int appearance = 0;              // 0 as the system, 1 light, 2 dark
    bool side_panel = true, inspector = true;
    void set_appearance(int a);
    void save();

private:
    void load();
    void startup();
    void open_window(const std::string& path);

    AdwApplication* app_ = nullptr;
    Options options_;
    psiview::Style stored_, started_;   // the settings in the file, and with the options of the command line
    int stored_appearance_ = 0, started_appearance_ = 0;
    bool options_used_ = false;
    std::string examples_folder_;
    std::vector<Example> examples_;
};
