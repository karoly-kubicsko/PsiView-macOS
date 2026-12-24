// What a line of sight meets in a scene, the light that comes from there, and what stands in the way of the light. The formulas
// are those of the shaders (linux/src/shaders.h), in double precision and for any place of the picture.
#pragma once

#include <cstdint>
#include <vector>

#include "psiview/scene.h"

namespace psiview {

// Linear light
struct Rgb {
    double r = 0, g = 0, b = 0;
};
inline Rgb operator+(const Rgb& a, const Rgb& b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
inline Rgb operator*(const Rgb& a, double s) { return {a.r * s, a.g * s, a.b * s}; }
inline Rgb operator*(const Rgb& a, const Rgb& b) { return {a.r * b.r, a.g * b.g, a.b * b.b}; }
inline Rgb mix(const Rgb& a, const Rgb& b, double t) { return a * (1 - t) + b * t; }

// The solid thing that is seen
struct Hit {
    double depth = 1e300;               // from the camera, along its axis (bohr)
    Vec3 at, normal;                    // in the axes of the camera; the normal points outwards
    Vec3 sight;                         // the direction of the line of sight
    Rgb colour;                         // of the material
    double glow = 0, tag = 0;           // as in pv_sphere
    int part = -1;                      // another number wherever colour or direction may jump; -1: nothing is there
    int body = -1;                      // of `Obstacles`: a sphere or a bar cannot stand in its own light
};
// A translucent thing in the way: its light has been multiplied by its opacity
struct Veil {
    double depth = 0;
    Rgb light;
    double alpha = 0;
    int part = 0;
};
struct Sight {
    Hit solid;
    std::vector<Veil> veils;            // from the front
};

class Tracer {
public:
    // For a picture of pixels: with the lines of surfaces in the mesh style, with the image of the slice, and without what is
    // hidden behind solid things. For a drawing: without lines, the slice with its fill only, everything translucent.
    enum class Purpose { picture, drawing };
    Tracer(const Scene& scene, Purpose purpose);

    // Through the place (x, y) of the picture, in points from the upper left corner: everything, or only the solid thing
    void look(double x, double y, Sight& sight) const;
    Hit solid(double x, double y) const;
    // The light of a solid thing: `open`, how open its surroundings are, and `sun`, how much of the main light arrives (0 ... 1);
    // `ink`: what an outline leaves of it
    Rgb shade(const Hit& hit, double open, double sun, double y, double ink = 1) const;
    Rgb background(double y) const;
    const Vec3& sun() const { return key_; }                                   // the direction towards the main light

    // Numbers of parts
    int bar_part(int bar) const { return bar_part_ + 4 * bar; }                // + 1: the second half, + 2: its end
    int head_part(int head) const { return head_part_ + 2 * head; }            // + 1: the base
    int surface_part(int surface) const { return surface_part_ + 16 * surface; }   // + how often the line of sight passes it
    static constexpr int kSlicePart = 0;
    static int veil_part(int surface, bool near) { return 1 + 2 * surface + (near ? 0 : 1); }
    int halo_part(int halo) const { return 1 + 2 * static_cast<int>(scene_.surfaces.size()) + halo; }

    // Where a point of the camera's space is in the picture; false: too near or behind the camera
    bool project(const Vec3& p, double& x, double& y) const;
    Vec3 to_camera(const Vec3& world) const { return scene_.camera.to_camera(world); }

private:
    struct Corner {
        double x = 0, y = 0;            // in the picture
        double w = 0, depth = 0;        // the weight of the corner between others; 0: too near to be drawn
    };
    Corner corner(const Vec3& world) const;
    Ray ray(double x, double y) const;
    void sort_into_cells();
    std::size_t cell_at(double x, double y) const;
    bool sphere(const Vec3& centre, double radius, const Ray& ray, double& t) const;
    bool bar(std::size_t k, const Ray& ray, Hit& hit) const;
    Rgb lit(const Rgb& albedo, const Vec3& n, const Vec3& v, double open, double sun, double& highlight) const;
    double fog(double distance) const;
    double distance_of(const Vec3& p) const { return perspective_ ? length(p) : -p.z; }
    Veil glass(const SurfaceLayer& layer, int number, const Rgb& base, const Vec3& at, Vec3 n, bool near, const Vec3& direction, double y) const;

    const Scene& scene_;
    const Purpose purpose_;
    bool perspective_ = true;
    double near_ = 0;
    double ax_ = 0, bx_ = 0, ay_ = 0, by_ = 0;                                 // the place in the plane of the picture: ax x + bx
    Vec3 key_, fill_, rim_, half_;
    Rgb top_, bottom_;

    std::vector<Vec3> centres_, halo_centres_, ends_;                          // in the axes of the camera
    std::vector<Rgb> sphere_colours_, bar_colours_, head_colours_, surface_colours_;
    std::vector<Corner> head_corners_;
    std::vector<std::vector<Corner>> corners_;                                 // of the surfaces
    int bar_part_ = 0, head_part_ = 0, surface_part_ = 0;

    // the picture in square cells, with the things that may be seen in each
    double cell_ = 1;
    int columns_ = 1, rows_ = 1;
    std::vector<std::uint32_t> first_, things_;
    std::vector<std::uint32_t> begins_;                                        // spheres, bars, heads, every surface, halos
};

// The solid things for rays in any direction: how far the way is free.
class Obstacles {
public:
    explicit Obstacles(const Scene& scene);
    // From a point in the axes of the camera, at most `reach`. `body` is left out (-1: nothing).
    double way(const Vec3& from, const Vec3& direction, double reach, int body, bool any) const;

private:
    struct Node {
        float lo[3], hi[3];
        std::uint32_t first = 0, count = 0;                                    // count 0: two nodes from `first` on
    };
    struct Thing {
        Vec3 a, b, c;                   // sphere: centre; bar: ends; triangle: corners
        double radius = 0;              // 0: a triangle
        int body = -1;
        bool is_bar = false;
    };
    void split(std::uint32_t node, std::vector<Box>& boxes);
    static double meet(const Thing& t, const Vec3& from, const Vec3& direction);
    std::vector<Thing> things_;
    std::vector<Node> nodes_;
};

}  // namespace psiview
