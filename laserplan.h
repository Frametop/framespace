// SteamVR's laser on ft-space's sheet, worked out (laser.h): where a laser point on the sheet is
// in the room, and the parts of the sheet the laser may land on, so it passes through the clear
// rest of the sheet to the panels behind. No SteamVR here (the tests use it). Header only.
#pragma once

#include "../avatar/view/mirror.h"
#include "chrome.h"
#include "world.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace laserplan {

using avatar::Vec;

// The room point at (x, y) on the sheet, as SteamVR's mouse events give it with a mouse scale of
// 1 x 1: x from the left, y up from the bottom, 0 to 1 across what an eye sees of the sheet.
inline Vec At(const mirror::Glass &g, double x, double y) { return g.centre + g.right * ((x - 0.5) * g.width) + g.up * ((y - 0.5) * g.height); }

// A part of the sheet in OpenVR's intersection mask's terms: from the top left, 0 to 1.
struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
};

constexpr double kMaskMargin = 0.03;   // of the sheet, round each scene's part: a ray needn't be exact

// What of the scenes a ray can do something with: windows and volumes whole, and of an immersive
// one, which is all round the viewer, only its input targets, so rays past them reach what's behind.
inline std::vector<world::Placed> Reachable(const std::vector<world::Placed> &scenes, const std::vector<world::Target> &targets) {
    std::vector<world::Placed> out;
    for (const world::Placed &s : scenes) {
        if (s.kind != FT_IMMERSIVE) {
            out.push_back(s);
            continue;
        }
        for (const world::Target &t : targets) {
            if (!t.input || t.app != s.app || t.scene != s.scene) continue;
            world::Placed p = s;
            p.pose = t.world;
            for (int k = 0; k < 3; ++k) p.lo[k] = t.centre[k] - t.half[k], p.hi[k] = t.centre[k] + t.half[k];
            out.push_back(p);
        }
    }
    return out;
}

// The part of the sheet each scene covers (its box, bar and close button) as seen from `eye`,
// grown by kMaskMargin and kept on the sheet. A scene with a corner at or behind the eye's plane
// through the sheet covers the whole sheet.
inline std::vector<Rect> Mask(const mirror::Glass &g, const Vec &eye, const std::vector<world::Placed> &scenes) {
    std::vector<Rect> out;
    for (const world::Placed &s : scenes) {
        float lo[3], hi[3];
        chrome::Reach(s, lo, hi);
        double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30;
        bool whole = false;
        for (int c = 0; c < 8 && !whole; ++c) {
            const float corner[3] = {(c & 1) ? hi[0] : lo[0], (c & 2) ? hi[1] : lo[1], (c & 4) ? hi[2] : lo[2]};
            float w[3];
            math34::Apply(s.pose, corner, w);
            const Vec p{w[0], w[1], w[2]}, ray = p - eye;
            const double toward = -ray.dot(g.out);   // the sheet faces the eye: `out` points back at it
            const double sheet = (eye - g.centre).dot(g.out);
            if (toward <= 1e-6 || sheet <= 1e-6) {
                whole = true;
                break;
            }
            const Vec q = eye + ray * (sheet / toward);
            const double x = (q - g.centre).dot(g.right) / g.width + 0.5, y = (q - g.centre).dot(g.up) / g.height + 0.5;
            x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        }
        if (whole) return {Rect{0, 0, 1, 1}};
        x0 = std::max(0.0, x0 - kMaskMargin), x1 = std::min(1.0, x1 + kMaskMargin);
        y0 = std::max(0.0, y0 - kMaskMargin), y1 = std::min(1.0, y1 + kMaskMargin);
        if (x1 <= x0 || y1 <= y0) continue;   // off the sheet
        out.push_back(Rect{float(x0), float(1 - y1), float(x1 - x0), float(y1 - y0)});
    }
    return out;
}

}  // namespace laserplan
