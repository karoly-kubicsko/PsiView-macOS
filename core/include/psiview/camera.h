// The camera: turning, moving and zooming with the pointer, smooth transitions, the projection.
#pragma once

#include <vector>

#include "psiview/math.h"

namespace psiview {

// The drawing area in points, with the parts of it that panels cover. The molecule is centred in the free part.
struct Viewport {
    double width = 800, height = 600;
    double left = 0, top = 0, right = 0, bottom = 0;
    double free_width() const { return std::max(40.0, width - left - right); }
    double free_height() const { return std::max(40.0, height - top - bottom); }
};
// The view for a picture of some shape (width / height): everything in the free part of `v` is in it. A narrow picture gets more
// above and below (which counts as covered: the field of view is that of the free part); nothing at the sides is cut off.
Viewport picture_view(const Viewport& v, double shape);

struct ViewState {
    Quat rotation;            // from world to camera axes (x right, y up, z towards the viewer)
    Vec3 target;              // the point the camera turns about (bohr)
    double distance = 20;     // of the camera from it
};

struct Ray {
    Vec3 origin, direction;   // in camera axes; the camera looks along -z
};

class Camera {
public:
    ViewState state;
    bool perspective = true;
    static constexpr double kFieldOfView = 30 * kPi / 180;   // vertical, of the free part of the view

    // ---- what the pointer does (positions in points from the upper left corner)
    // Drag from one point to another: a virtual trackball around the centre of the free area; near its rim the
    // molecule turns about the line of sight.
    void turn(double x0, double y0, double x1, double y1, const Viewport& v);
    void turn_about(const Vec3& camera_axis, double angle);
    void move(double dx, double dy, const Viewport& v);
    void zoom(double factor);                                // > 1: closer
    // The molecule goes on turning after a quick release.
    void release(double seconds_since_last_move);
    void stop();

    // ---- transitions and motion in time
    void go_to(const ViewState& goal, double seconds = 0.45);
    // Moves the camera to the time `now` (s); true while it is in motion.
    bool advance(double now);
    void finish() { if (travelling_) state = goal_; stop(); }   // at once at the goal
    bool moving() const { return travelling_ || spin_speed_ != 0; }

    // The state that shows every point (with its radius) for a view with these axes.
    ViewState fit(const std::vector<Vec3>& points, const std::vector<double>& radii, const Vec3& right, const Vec3& up,
                  const Vec3& toward, const Viewport& v) const;

    // ---- projection
    Vec3 to_camera(const Vec3& world) const { return state.rotation.rotate(world - state.target) - Vec3{0, 0, state.distance}; }
    Vec3 to_world(const Vec3& camera) const { return state.rotation.conjugate().rotate(camera + Vec3{0, 0, state.distance}) + state.target; }
    Mat4 view_matrix() const;
    // Depth from 0 (near) to 1 (far), as Metal; OpenGL: -1 to 1. `jitter`: a shift of the picture in pixels.
    Mat4 projection_matrix(const Viewport& v, double near, double far, bool zero_to_one, double jitter_x = 0, double jitter_y = 0,
                           double pixel_width = 0, double pixel_height = 0) const;
    // Position on the screen in points; false behind the camera.
    bool project(const Vec3& world, const Viewport& v, double& x, double& y) const;
    Ray ray(double x, double y, const Viewport& v) const;
    // Bohr per point at the depth of the target.
    double scale(const Viewport& v) const;

private:
    Vec3 on_ball(double x, double y, const Viewport& v) const;
    ViewState from_, goal_;
    double begin_ = -1, duration_ = 0, last_ = -1;
    bool travelling_ = false;
    Vec3 spin_axis_{0, 1, 0};
    double spin_speed_ = 0;                                  // radians per second
    double last_angle_ = 0;
    Vec3 last_axis_{0, 1, 0};
};

}  // namespace psiview
