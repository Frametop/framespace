// Where ft-space's sheet goes (backend.h): a plane facing the head through the nearest scene, as
// big as what both eyes see of every scene and no bigger than they can see, square. Header
// only, no SteamVR or GPU (the tests use it).
#pragma once

#include "../avatar/vec.h"
#include "world.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sheetplan {

using avatar::Vec;

constexpr double kNear = 0.03, kFar = 60;         // what's drawn: metres from an eye
constexpr double kMargin = 1.1;                   // the sheet may reach this much past what the eyes see
constexpr double kPad = 0.02;                     // metres round what's drawn, for the edges' smoothing
constexpr double kNearest = 0.3, kFarthest = 4;   // the sheet stands this near or far

// SteamVR's 3x4 row-major pose.
struct Pose {
    float m[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
};

inline Pose Mul(const Pose &a, const Pose &b) {
    Pose r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j) r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + (j == 3 ? a.m[i][3] : 0);
    return r;
}

// The head when a picture is drawn.
struct Head {
    Pose pose;              // the head -> the room
    Pose eyeToHead[2];      // left, right
    float raw[2][4];        // each eye's lens: GetProjectionRaw's left, right, top, bottom (top < 0)
};

inline Pose EyePose(const Head &h, int eye) { return Mul(h.pose, h.eyeToHead[eye]); }

// A head with no headset (pictures, the headless space): its eyes' middle at `mid`, looking
// level along `ahead`, the eyes `apart` metres apart, each lens `lens` tangents each way.
inline Head HeadAt(const Vec &mid, const Vec &ahead, double apart = 0.064, float lens = 1.2f) {
    Head h;
    const Vec back = (ahead * -1).unit(), up{0, 1, 0}, right = up.cross(back).unit();
    const Vec axes[3] = {right, up, back};
    for (int c = 0; c < 3; ++c) h.pose.m[0][c] = float(axes[c].x), h.pose.m[1][c] = float(axes[c].y), h.pose.m[2][c] = float(axes[c].z);
    h.pose.m[0][3] = float(mid.x), h.pose.m[1][3] = float(mid.y), h.pose.m[2][3] = float(mid.z);
    for (int e = 0; e < 2; ++e) {
        h.eyeToHead[e].m[0][3] = float((e ? 1 : -1) * apart / 2);
        h.raw[e][0] = -lens, h.raw[e][1] = lens, h.raw[e][2] = -lens, h.raw[e][3] = lens;
    }
    return h;
}

struct Plan {
    Vec centre, right, up, out;
    double side = 0;    // metres
    bool any = false;   // something is in front of the eyes to draw
};

inline Plan Place(const Head &h, const std::vector<world::Draw> &draws) {
    auto col = [](const Pose &m, int c) { return Vec{m.m[0][c], m.m[1][c], m.m[2][c]}; };
    Plan p;
    const Vec right = col(h.pose, 0).unit(), up = col(h.pose, 1).unit(), back = col(h.pose, 2).unit(), ahead = back * -1;
    const Vec eye[2] = {col(EyePose(h, 0), 3), col(EyePose(h, 1), 3)};
    const Vec between = (eye[0] + eye[1]) * 0.5;
    // every corner of every box, in the room
    std::vector<Vec> pts;
    double nearest = kFarthest;
    for (const world::Draw &d : draws) {
        for (int c = 0; c < 8; ++c) {
            const float corner[3] = {(c & 1) ? d.hi[0] : d.lo[0], (c & 2) ? d.hi[1] : d.lo[1], (c & 4) ? d.hi[2] : d.lo[2]};
            float w[3];
            math34::Apply(d.world, corner, w);
            pts.push_back({w[0], w[1], w[2]});
        }
        const float mid[3] = {(d.lo[0] + d.hi[0]) / 2, (d.lo[1] + d.hi[1]) / 2, (d.lo[2] + d.hi[2]) / 2};
        float w[3];
        math34::Apply(d.world, mid, w);
        const double depth = (Vec{w[0], w[1], w[2]} - between).dot(ahead);
        if (depth > 0.05) nearest = std::min(nearest, depth);
    }
    if (pts.empty()) return p;
    const double dist = std::min(std::max(nearest, kNearest), kFarthest);
    const Vec c0 = between + ahead * dist;
    // what both eyes see at that distance
    double fl = 0, fr = 0, ft = 0, fb = 0;
    for (int e = 0; e < 2; ++e)
        fl = std::min(fl, double(h.raw[e][0])), fr = std::max(fr, double(h.raw[e][1])), ft = std::max(ft, double(-h.raw[e][2])), fb = std::max(fb, double(h.raw[e][3]));
    const double halfApart = (eye[1] - eye[0]).norm() / 2;
    const double vx0 = (fl * dist - halfApart) * kMargin, vx1 = (fr * dist + halfApart) * kMargin, vy0 = -fb * dist * kMargin, vy1 = ft * dist * kMargin;
    double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
    bool all = false;   // something is beside or behind an eye: as much as the eyes see
    for (const Vec &pt : pts)
        for (int e = 0; e < 2; ++e) {
            const Vec v = pt - eye[e];
            const double along = v.dot(ahead);
            if (along < 0.05) {
                all = true;
                continue;
            }
            const Vec x = eye[e] + v * ((c0 - eye[e]).dot(ahead) / along) - c0;
            x0 = std::min(x0, x.dot(right)), x1 = std::max(x1, x.dot(right)), y0 = std::min(y0, x.dot(up)), y1 = std::max(y1, x.dot(up));
        }
    if (all) x0 = vx0, x1 = vx1, y0 = vy0, y1 = vy1;
    x0 = std::max(x0 - kPad, vx0), x1 = std::min(x1 + kPad, vx1), y0 = std::max(y0 - kPad, vy0), y1 = std::min(y1 + kPad, vy1);
    if (!(x1 > x0 && y1 > y0)) return p;
    p.side = std::max(x1 - x0, y1 - y0);
    p.centre = c0 + right * ((x0 + x1) / 2) + up * ((y0 + y1) / 2);
    p.right = right, p.up = up, p.out = back;
    p.any = true;
    return p;
}

}  // namespace sheetplan
