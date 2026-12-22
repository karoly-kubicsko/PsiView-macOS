#include "off_screen.h"

#include <stdexcept>

OffScreen::OffScreen() {
    EGLint major, minor;
    if (epoxy_has_egl() && epoxy_has_egl_extension(EGL_NO_DISPLAY, "EGL_MESA_platform_surfaceless"))
        display_ = eglGetPlatformDisplayEXT(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    if (epoxy_has_egl() && (display_ == EGL_NO_DISPLAY || !eglInitialize(display_, &major, &minor))) {
        display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (display_ != EGL_NO_DISPLAY && !eglInitialize(display_, &major, &minor)) display_ = EGL_NO_DISPLAY;
    }
    if (display_ == EGL_NO_DISPLAY) throw std::runtime_error("no graphics driver was found (EGL)");
    try {
        const EGLint wanted[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
        EGLConfig config;
        EGLint n = 0;
        eglBindAPI(EGL_OPENGL_API);
        if (!eglChooseConfig(display_, wanted, &config, 1, &n) || n < 1) throw std::runtime_error("the graphics driver has no OpenGL");
        const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
        context_ = eglCreateContext(display_, config, EGL_NO_CONTEXT, version);
        const EGLint size[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
        surface_ = eglCreatePbufferSurface(display_, config, size);
        if (context_ == EGL_NO_CONTEXT || !eglMakeCurrent(display_, surface_, surface_, context_)) throw std::runtime_error("OpenGL 3.3 could not be started");
    } catch (...) {
        close();
        throw;
    }
}

OffScreen::~OffScreen() { close(); }

void OffScreen::close() {
    eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
    if (context_ != EGL_NO_CONTEXT) eglDestroyContext(display_, context_);
    eglTerminate(display_);
}
