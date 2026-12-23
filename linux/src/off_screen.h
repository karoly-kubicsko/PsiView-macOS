// An OpenGL context without a window: for pictures from the command line and for the tests.
#pragma once

#include <epoxy/egl.h>

class OffScreen {
public:
    OffScreen();     // throws std::runtime_error where there is no graphics driver
    ~OffScreen();
    OffScreen(const OffScreen&) = delete;
    OffScreen& operator=(const OffScreen&) = delete;

private:
    void close();

    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface surface_ = EGL_NO_SURFACE;
};
