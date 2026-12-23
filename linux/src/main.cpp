#include <cstdio>

#include <clocale>

#include "application.h"
#include "command_line.h"

int main(int argc, char** argv) {
    const Options o = read_command_line(argc, argv);
    if (!o.error.empty()) {
        std::fprintf(stderr, "psiview: %s\nTry psiview --help.\n", o.error.c_str());
        return 2;
    }
    if (o.help) {
        std::fputs(kUsage, stdout);
        return 0;
    }
    if (o.version) {
        std::printf("ΨView %s\n", PSIVIEW_VERSION);
        return 0;
    }
    if (!o.picture.empty()) return make_picture(o);
    gtk_disable_setlocale();
    std::setlocale(LC_ALL, "");
    std::setlocale(LC_NUMERIC, "C");   // numbers with a decimal point, as in the files and in ΨLab
    Application app;
    return app.run(argc, argv, o);
}
