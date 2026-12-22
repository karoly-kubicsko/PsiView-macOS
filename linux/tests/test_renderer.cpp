// The renderer, without a window: what it draws is looked at pixel by pixel. Runs with a graphics card or with Mesa's
// software rasteriser; on a machine without OpenGL it is skipped (exit status 77).
#include <algorithm>
#include <cmath>
#include <memory>
#include <random>

#include "check.h"
#include "gl_renderer.h"
#include "off_screen.h"
#include "psiview/analysis.h"
#include "psiview/elements.h"
#include "psiview/readers.h"

using namespace psiview;

namespace {

std::unique_ptr<GLRenderer> renderer;

struct Pixel {
    int r, g, b, a;
};
Pixel at(const Image& im, int x, int y) {
    const std::uint8_t* p = &im.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.width) + static_cast<std::size_t>(x)) * 4];
    return {p[0], p[1], p[2], p[3]};
}
int black(const Image& im) {
    int n = 0;
    for (int y = 0; y < im.height; ++y)
        for (int x = 0; x < im.width; ++x) {
            const Pixel p = at(im, x, y);
            n += p.r + p.g + p.b == 0;
        }
    return n;
}

std::shared_ptr<Document> atom(const char* symbol) { return std::make_shared<Document>(read_text(std::string("1\n\n") + symbol + " 0 0 0\n", "atom.xyz")); }

std::shared_ptr<const Surface> surface_of(const std::shared_ptr<const Document>& d, const FieldChoice& c, int points) {
    const SampledField f(d, c);
    SurfaceOptions o;
    o.level = f.default_level();
    o.max_points = static_cast<std::size_t>(points);
    return std::make_shared<Surface>(compute_surface(*f.field, f.survey, o));
}

// What draw() puts into a frame buffer, read back from the upper left corner
struct Window {
    GLuint buffer = 0, colour = 0;
    int width, height;
    Window(int w, int h) : width(w), height(h) {
        glGenTextures(1, &colour);
        glBindTexture(GL_TEXTURE_2D, colour);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glGenFramebuffers(1, &buffer);
        glBindFramebuffer(GL_FRAMEBUFFER, buffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colour, 0);
    }
    ~Window() {
        glDeleteFramebuffers(1, &buffer);
        glDeleteTextures(1, &colour);
    }
    Image read() const {
        Image im;
        im.width = width;
        im.height = height;
        im.rgba.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
        std::vector<std::uint8_t> raw(im.rgba.size());
        glBindFramebuffer(GL_FRAMEBUFFER, buffer);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
        const std::size_t row = static_cast<std::size_t>(width) * 4;
        for (int y = 0; y < height; ++y) std::copy_n(raw.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(height - 1 - y) * row), row, im.rgba.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * row));
        return im;
    }
};

}  // namespace

TEST(an_atom_is_a_disc_in_the_middle) {
    for (const bool perspective : {false, true}) {
        Viewer v;
        Style s;
        s.perspective = perspective;
        s.representation = Representation::spheres;   // as large as its van der Waals sphere
        v.set_style(s);
        v.set_viewport({300, 300});
        v.set_document(atom("O"));
        const Image im = renderer->picture(v, 300, 300, true, 4);
        CHECK_EQ(im.width, 300);
        const Pixel middle = at(im, 150, 150), corner = at(im, 2, 2);
        CHECK(middle.a == 255 && middle.r > 150 && middle.g < 0.6 * middle.r && middle.b < 0.6 * middle.r);   // oxygen is red
        CHECK_EQ(corner.a, 0);
        // round, and as wide as the camera says
        int left = 300, right = 0, top = 300, bottom = 0;
        for (int y = 0; y < 300; ++y)
            for (int x = 0; x < 300; ++x)
                if (at(im, x, y).a > 127) {
                    left = std::min(left, x);
                    right = std::max(right, x);
                    top = std::min(top, y);
                    bottom = std::max(bottom, y);
                }
        CHECK_NEAR(right - left, bottom - top, 1);
        CHECK_NEAR(0.5 * (left + right), 149.5, 1);
        CHECK_NEAR(0.5 * (top + bottom), 149.5, 1);
        CHECK(right - left > 100 && right - left < 290);
    }
}

TEST(no_view_has_holes) {
    // Halos, translucent surfaces, slices and bonds from many directions: a single value that is not a number would show as
    // a black spot
    const auto d = std::make_shared<const Document>(read_file(PSIVIEW_EXAMPLES "/water.out"));
    const auto surface = surface_of(d, {FieldKind::orbital, 0, 4}, 40000);
    std::mt19937 random(7);
    std::uniform_real_distribution<double> angle(-3.1, 3.1);
    int spots = 0;
    for (int k = 0; k < 60; ++k) {
        Viewer v;
        Style s;
        s.perspective = k % 2 == 0;
        s.surface = static_cast<SurfaceLook>(k / 2 % 3);
        s.outlines = false;
        s.palette = k % static_cast<int>(palettes().size());
        s.background = Background::white;
        v.set_style(s);
        v.set_viewport({200, 160});
        v.set_document(d);
        if (k % 3) v.set_surface(surface);
        v.select({0, 1, 2});
        if (k > 5) v.turn(angle(random), angle(random));   // the first ones look straight along an axis
        else v.look_along(k % 3, k > 2);
        for (double t = 0; t < 2; t += 0.1) v.advance(t);
        spots += black(renderer->picture(v, 200, 160, false, 3));
    }
    CHECK_EQ(spots, 0);
}

TEST(atoms_seen_through_their_centre) {
    // the line of sight through the very centre of a sphere and of its halo, where rounding matters most
    int spots = 0;
    for (int k = 0; k < 40; ++k) {
        Viewer v;
        Style s;
        s.perspective = k % 2 == 0;
        s.background = Background::white;
        v.set_style(s);
        v.set_viewport({64.0 + k, 64});
        v.set_document(atom(k % 3 ? "H" : "Au"));
        v.select({0});
        v.zoom(0.7 + 0.05 * k);
        spots += black(renderer->picture(v, 65 + k, 65, false, 8));
    }
    CHECK_EQ(spots, 0);
}

TEST(the_window_shows_the_picture) {
    const auto d = std::make_shared<const Document>(read_file(PSIVIEW_EXAMPLES "/water.out"));
    Viewer v;
    v.set_viewport({320, 240});
    v.set_document(d);
    v.set_surface(surface_of(d, {FieldKind::orbital, 0, 4}, 40000));
    const Window w(320, 240);
    int pictures = 1;
    while (renderer->draw(v, 320, 240, w.buffer, {}, false, false) && pictures < 100) ++pictures;
    CHECK(pictures > 1 && pictures < 100);   // the series ends
    CHECK(!renderer->draw(v, 320, 240, w.buffer, {}, false, false));
    const Image seen = w.read(), picture = renderer->picture(v, 320, 240, false, 16);
    double sum = 0;
    int far = 0;
    for (std::size_t i = 0; i < seen.rgba.size(); ++i) {
        const int x = std::abs(int(seen.rgba[i]) - int(picture.rgba[i]));
        sum += x;
        far += x > 60;
    }
    CHECK(sum / static_cast<double>(seen.rgba.size()) < 1.5);
    CHECK(far < static_cast<int>(seen.rgba.size() / 400));

    // while something moves the series does not go on where the processor draws, and the picture is much the same
    v.turn(0.4, 0.1);
    renderer->draw(v, 320, 240, w.buffer, {}, false, true);
    const Image moving = w.read();
    CHECK_EQ(black(moving), 0);
    while (renderer->draw(v, 320, 240, w.buffer, {}, false, false)) {}
    const Image still = w.read();
    sum = 0;
    for (std::size_t i = 0; i < still.rgba.size(); ++i) sum += std::abs(int(moving.rgba[i]) - int(still.rgba[i]));
    CHECK(sum / static_cast<double>(still.rgba.size()) < 6);
}

TEST(panes_of_glass) {
    Viewer v;
    Style s;
    s.background = Background::black;
    v.set_style(s);
    v.set_viewport({300, 200});
    v.set_document(atom("O"));
    const Window w(300, 200);
    GlassPane pane;
    pane.x = 20;
    pane.y = 30;
    pane.width = 90;
    pane.height = 120;
    while (renderer->draw(v, 300, 200, w.buffer, {pane}, false, false)) {}
    const Image light = w.read();
    CHECK(at(light, 60, 90).r > 120);     // a light pane over a black background
    CHECK(at(light, 60, 10).r < 60);      // above it
    CHECK(at(light, 21, 31).r < 90);      // its corner is round
    CHECK(at(light, 290, 190).r < 20);    // far from it
    pane.visible = 0;
    while (renderer->draw(v, 300, 200, w.buffer, {pane}, false, false)) {}
    CHECK(at(w.read(), 60, 90).r < 20);
}

TEST(labels_and_axes) {
    const auto d = std::make_shared<const Document>(read_file(PSIVIEW_EXAMPLES "/water.out"));
    Viewer v;
    Style s;
    s.background = Background::white;
    v.set_style(s);
    v.set_viewport({300, 300});
    v.set_document(d);
    const Image plain = renderer->picture(v, 300, 300, false, 4);
    s.labels = LabelKind::elements;
    s.axes = true;
    v.set_style(s);
    const Image marked = renderer->picture(v, 300, 300, false, 4);
    int different = 0;
    for (std::size_t i = 0; i < plain.rgba.size(); i += 4) different += std::abs(int(plain.rgba[i]) - int(marked.rgba[i])) > 40;
    CHECK(different > 200);
}

TEST(pictures_of_every_size) {
    const auto d = std::make_shared<const Document>(read_file(PSIVIEW_EXAMPLES "/ethylene.out"));
    Viewer v;
    v.set_viewport({900, 600, 280, 280, 60, 20});   // between two panels
    v.set_document(d);
    for (const auto& [width, height] : {std::pair{1, 1}, {17, 400}, {1201, 33}, {700, 500}}) {
        const Image im = renderer->picture(v, width, height, false, 1);
        CHECK_EQ(im.width, width);
        CHECK_EQ(im.height, height);
        CHECK_EQ(im.rgba.size(), static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    }
    // the molecule is in the middle of the picture, whatever the panels hide in the window
    const Image im = renderer->picture(v, 600, 400, true, 2);
    double x = 0, y = 0, n = 0;
    for (int j = 0; j < 400; ++j)
        for (int i = 0; i < 600; ++i)
            if (at(im, i, j).a > 127) {
                x += i;
                y += j;
                ++n;
            }
    CHECK(n > 5000);
    CHECK_NEAR(x / n, 299.5, 12);
    CHECK_NEAR(y / n, 199.5, 12);
    // a tall and a wide one show all of it: nothing at their edges
    for (const auto& [width, height] : {std::pair{150, 500}, {500, 150}}) {
        const Image tall = renderer->picture(v, width, height, true, 1);
        int edge = 0;
        for (int j = 0; j < height; ++j) edge += at(tall, 0, j).a + at(tall, width - 1, j).a;
        for (int i = 0; i < width; ++i) edge += at(tall, i, 0).a + at(tall, i, height - 1).a;
        CHECK_EQ(edge, 0);
        CHECK_EQ(at(tall, width / 2, height / 2).a, 255);
    }
}

TEST(no_error_was_left) { CHECK_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR)); }

namespace {
TEST_MAIN_NAMED(run)
}

int main() {
    std::unique_ptr<OffScreen> context;
    try {
        context = std::make_unique<OffScreen>();
    } catch (const std::exception& e) {
        std::printf("skipped: %s\n", e.what());
        return 77;
    }
    renderer = std::make_unique<GLRenderer>();
    std::printf("%s\n", renderer->name().c_str());
    const int status = run();
    renderer.reset();
    return status;
}
