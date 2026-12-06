// A volume in the shared space (README.md): a model standing in the room, drawn for each eye on
// a sheet that faces you, the way a person in a shared room is (../avatar/room/billboard.h), so
// it has depth of its own in front of the sheet and behind it. The sums: where a volume stands,
// the skinning matrices that stand it there, the sheet it is drawn on, and when a still head
// needs no new picture.
//
// A volume's model is a model file's body (../avatar/bodyfile.h), drawn rigid: it never moves
// its bones, so every bone takes its rest pose to the room the same way.
//
// Header only, no GPU or SteamVR calls (the tests use it); Load reads a file.
#pragma once

#include "../avatar/bodyfile.h"
#include "../avatar/modelfile.h"
#include "../avatar/room/billboard.h"
#include "../avatar/view/viewmath.h"

#include <cmath>
#include <string>
#include <vector>

namespace volume {

using avatar::Vec;

constexpr double kPi = 3.14159265358979323846;
constexpr int kMax = 8;                          // volumes at once: each is one of SteamVR's 128 overlays, and a draw
constexpr double kSmallest = 0.05, kLargest = 10;   // a model's scale, at the least and the most
constexpr double kReach = 20;                    // metres from the room's middle a volume may stand, each way
constexpr double kAhead = 1.2;                   // a volume stood in front of you stands this far ahead, on the floor
constexpr double kStill = 0.0005;                // a head whose eyes moved less than this, metres, sees the picture it last saw
constexpr double kEyeReach = 0.1;                // metres from the head's middle to its eyes, and a little more

// A model file's body, and the name the file gives the model. False with `err` for a file that
// can't be read or has hands and no body.
inline bool Load(const std::string &path, bodyfile::Body &body, std::string &name, std::string &err) {
    modelfile::Model model;
    bool has = false;
    if (!bodyfile::ReadFile(path, model, body, has, err)) return false;
    if (!has) return err = path + " has hands and no body", false;
    name = model.info.name;
    return true;
}

// Where a volume stands: its model's own origin (the point under its hips, on its floor) at
// `at`, turned `yaw` radians about up from facing -z (a positive turn is to the left, seen from
// above), `scale` times its own size.
struct Place {
    Vec at;
    double yaw = 0;
    double scale = 1;
};

inline bool Valid(const Place &p) {
    const double c[3] = {p.at.x, p.at.y, p.at.z};
    for (const double v : c)
        if (!std::isfinite(v) || std::fabs(v) > kReach) return false;
    return std::isfinite(p.yaw) && std::fabs(p.yaw) < 1e3 && p.scale >= kSmallest && p.scale <= kLargest;
}

// Every bone's skinning matrix for a model standing rigid at `p` (row-major 3x4, as
// bodypose::Solver::Matrices gives them): each takes a point of the model at rest, metres, to the room.
inline void Bones(const Place &p, float out[bodyfile::kRoles][12]) {
    const double c = std::cos(p.yaw), s = std::sin(p.yaw), k = p.scale;
    const double m[12] = {c * k, 0, s * k, p.at.x, 0, k, 0, p.at.y, -s * k, 0, c * k, p.at.z};
    for (int r = 0; r < bodyfile::kRoles; ++r)
        for (int i = 0; i < 12; ++i) out[r][i] = float(m[i]);
}

// The turn that has a model at `at` face `viewer`, taken level. 0 (facing -z) for a viewer
// straight over it.
inline double Facing(const Vec &at, const Vec &viewer) {
    const double dx = viewer.x - at.x, dz = viewer.z - at.z;
    if (std::hypot(dx, dz) < 1e-6) return 0;
    return std::atan2(-dx, -dz);   // the model's front, (-sin yaw, -cos yaw) level, toward the viewer
}

// A volume stood in front of someone whose eyes are at `between` and who looks along `ahead`:
// kAhead ahead of them, level, on the floor at height `floor`, facing them.
inline Place Ahead(const Vec &between, const Vec &ahead, double floor, double scale = 1) {
    Vec level{ahead.x, 0, ahead.z};
    level = level.norm() > 1e-3 ? level.unit() : Vec{0, 0, -1};
    Place p;
    p.at = Vec{between.x, floor, between.z} + level * kAhead;
    p.yaw = Facing(p.at, between);
    p.scale = scale;
    return p;
}

// What both eyes see of a volume: the sheet it is drawn on, and each eye's view through it.
struct View {
    billboard::Sheet sheet;
    viewmath::Mat4 clip[2];
    bool sees[2] = {};   // the eye has a view: it isn't at the sheet's plane or behind it
};

// A volume whose model at rest is within `rest` (billboard::Balls) standing at `p`, seen by
// eyes at `eyes` (left, right), on a square sheet. False when there is nothing to see of it:
// no model, all of it right up against an eye, or neither eye in front of the sheet.
inline bool Seen(const std::vector<billboard::Ball> &rest, const Place &p, const Vec eyes[2], View &out) {
    float bones[bodyfile::kRoles][12];
    Bones(p, bones);
    if (!billboard::Around(billboard::Posed(rest, bones), eyes, 1, out.sheet)) return false;
    for (int e = 0; e < 2; ++e) out.sees[e] = billboard::EyeView(out.sheet, eyes[e], out.clip[e]);
    return out.sees[0] || out.sees[1];
}

// Whether a head pose (SteamVR's row-major 3x4) moved enough since `before` that its eyes moved
// kStill or more: its middle, or a point kEyeReach out along any of its axes. The head is
// compared and not the eyes: on the Frame the eye tracker moves each eye's place in the head
// (SteamVR's eye-to-head transform) by up to a millimetre at every sample, head still or not,
// and a picture drawn from where the eyes were a moment ago looks the same.
inline bool Moved(const double before[3][4], const double now[3][4]) {
    for (int c = 0; c < 4; ++c) {
        double d = 0;
        for (int r = 0; r < 3; ++r) d += (now[r][c] - before[r][c]) * (now[r][c] - before[r][c]);
        if (std::sqrt(d) * (c < 3 ? kEyeReach : 1) >= kStill) return true;
    }
    return false;
}

}  // namespace volume
