// Where framespace's panes go (panes.h): the invisible surfaces SteamVR's laser lands on, one for
// each window, each volume, and each thing an immersive space lets you point at. A pane only has
// to be in the way of any ray aimed at what it's for; what the ray meets past it is Cast's to
// find (input.h). So a pane stands where its scene does, rather than on the sheet everything is
// drawn on, which is nearer, moves with the head, and is hit away from where the content shows.
// No SteamVR here (the tests use it). Header only.
#pragma once

#include "../lib/draw/vec.h"
#include "chrome.h"
#include "world.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace paneplan {

using avatar::Vec;

constexpr double kMargin = 0.04;    // metres past what it's for, each side: a hand's ray crosses it off from the eye's
constexpr double kNearest = 0.15;   // an eye nearer than this is in it: none
constexpr double kMost = 5;         // metres across, at the most
constexpr size_t kCount = 24;       // panes, at the most

struct Pane {
    uint64_t app = 0;
    uint32_t scene = 0, entity = 0;   // entity: in an immersive space, whose box it's for
    bool window = false;              // on a window's glass; the others face the viewer
    Vec centre, right, up, out;       // `out` is its face's way; a right hand's
    double w = 0, h = 0;              // metres

    bool For(const Pane &o) const { return app == o.app && scene == o.scene && entity == o.entity; }
};

// The room point (x, y) metres from a pane's lower left corner.
inline Vec At(const Pane &p, double x, double y) { return p.centre + p.right * (x - p.w / 2) + p.up * (y - p.h / 2); }

inline Vec Point(const math34::M &m, float x, float y, float z) {
    const float p[3] = {x, y, z};
    float w[3];
    math34::Apply(m, p, w);
    return {w[0], w[1], w[2]};
}

// A window's: on its glass, over its bar and close button too.
inline Pane OnGlass(const world::Placed &s) {
    float lo[3], hi[3];
    chrome::Reach(s, lo, hi);
    Pane p;
    p.app = s.app, p.scene = s.scene, p.window = true;
    const Vec x{s.pose.m[0], s.pose.m[4], s.pose.m[8]}, y{s.pose.m[1], s.pose.m[5], s.pose.m[9]}, z{s.pose.m[2], s.pose.m[6], s.pose.m[10]};
    p.right = x.unit(), p.up = y.unit(), p.out = z.unit();
    p.w = (hi[0] - lo[0]) * x.norm() + 2 * kMargin, p.h = (hi[1] - lo[1]) * y.norm() + 2 * kMargin;
    p.centre = Point(s.pose, (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, s.lo[2]);
    return p;
}

// One facing `eye` through the middle of the box `lo` to `hi` in `pose`'s space, covering what
// the eye sees of it. False when the eye is in it.
inline bool Facing(const math34::M &pose, const float lo[3], const float hi[3], const Vec &eye, Pane &p) {
    p.centre = Point(pose, (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2);
    const Vec to = eye - p.centre;
    const double away = to.norm();
    if (!(away > kNearest)) return false;
    p.out = to.unit();
    p.right = Vec{0, 1, 0}.cross(p.out).unit();
    if (p.right.norm() < 0.5) p.right = {1, 0, 0};   // straight above or below
    p.up = p.out.cross(p.right).unit();
    double x = 0, y = 0;
    for (int c = 0; c < 8; ++c) {
        const Vec v = Point(pose, (c & 1) ? hi[0] : lo[0], (c & 2) ? hi[1] : lo[1], (c & 4) ? hi[2] : lo[2]) - p.centre;
        // as the eye sees it at the pane's distance; one beside the eye, as it stands
        const double along = away - v.dot(p.out), k = along > kNearest ? std::max(1.0, away / along) : 1.0;
        x = std::max(x, std::fabs(v.dot(p.right)) * k), y = std::max(y, std::fabs(v.dot(p.up)) * k);
    }
    p.w = std::min(2 * (x + kMargin), kMost), p.h = std::min(2 * (y + kMargin), kMost);
    return true;
}

inline std::vector<Pane> Plan(const std::vector<world::Placed> &scenes, const std::vector<world::Target> &targets, const Vec &eye) {
    std::vector<Pane> out;
    for (const world::Placed &s : scenes) {
        if (out.size() >= kCount) break;
        if (s.kind == FT_WINDOW) {
            out.push_back(OnGlass(s));
        } else if (s.kind != FT_IMMERSIVE) {
            float lo[3], hi[3];
            chrome::Reach(s, lo, hi);
            Pane p;
            p.app = s.app, p.scene = s.scene;
            if (Facing(s.pose, lo, hi, eye, p)) out.push_back(p);
        } else {
            // all round the viewer: only what it takes input on, so rays past that reach what's behind
            for (const world::Target &t : targets) {
                if (!t.input || t.app != s.app || t.scene != s.scene || out.size() >= kCount) continue;
                float lo[3], hi[3];
                for (int k = 0; k < 3; ++k) lo[k] = t.centre[k] - t.half[k], hi[k] = t.centre[k] + t.half[k];
                Pane p;
                p.app = t.app, p.scene = t.scene, p.entity = t.entity;
                if (Facing(t.world, lo, hi, eye, p)) out.push_back(p);
            }
        }
    }
    return out;
}

// Whether a pane standing at `is` is worth moving to `to`. A window's follows it exactly; one
// that only faces the viewer stands still while the head sways, so a point read on it is where
// SteamVR saw it.
inline bool Stale(const Pane &is, const Pane &to) {
    const double centre = (is.centre - to.centre).norm(), w = std::fabs(is.w - to.w), h = std::fabs(is.h - to.h);
    if (to.window)
        return centre > 0.0005 || w > 0.0005 || h > 0.0005 || (is.right - to.right).norm() > 0.0005 || (is.up - to.up).norm() > 0.0005;
    return centre > 0.01 || w > 0.1 * is.w || h > 0.1 * is.h || is.out.dot(to.out) < 0.995;   // 5.7 degrees
}

}  // namespace paneplan
