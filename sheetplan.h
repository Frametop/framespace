// Where ft-space's sheet goes (backend.h): a plane facing the head through the nearest scene in
// sight, as big as what the eyes see of every scene, and how many pixels that takes. Header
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
constexpr double kClip = 0.05;                    // metres ahead of an eye what's drawn begins to count
constexpr int kStep = 128;                        // the picture's size goes in steps of this many pixels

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
    double sharp = 900;     // pixels a tangent worth drawing: what the displays show, and some to spare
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
    double width = 0, height = 0;   // metres
    double away = 0;                // metres from between the eyes
    bool any = false;               // something is in the eyes' sight to draw
};

// A rectangle, in tangents from an eye or metres on the sheet.
struct Rect {
    double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
    bool some() const { return x1 > x0 && y1 > y0; }
    void Take(double x, double y) { x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y); }
};

// What an eye sees of a box, whose corners (the bits of their number: x, y, z) are at `c` right
// of, above and ahead of it: in tangents, no more than `lens` takes in. `nearest`: how far ahead
// the nearest of it is.
inline Rect Sight(const Vec c[8], const Rect &lens, double &nearest) {
    Rect r;
    nearest = 1e9;
    for (int a = 0; a < 8; ++a) {
        if (c[a].z >= kClip) r.Take(c[a].x / c[a].z, c[a].y / c[a].z), nearest = std::min(nearest, c[a].z);
        // where its edges come out from behind the eye
        for (int bit = 1; bit < 8; bit <<= 1) {
            const Vec &p = c[a], &q = c[a | bit];
            if ((a & bit) || (p.z >= kClip) == (q.z >= kClip)) continue;
            const Vec at = p + (q - p) * ((kClip - p.z) / (q.z - p.z));
            r.Take(at.x / kClip, at.y / kClip), nearest = kClip;
        }
    }
    r.x0 = std::max(r.x0, lens.x0), r.x1 = std::min(r.x1, lens.x1), r.y0 = std::max(r.y0, lens.y0), r.y1 = std::min(r.y1, lens.y1);
    return r;
}

inline Plan Place(const Head &h, const std::vector<world::Draw> &draws) {
    auto col = [](const Pose &m, int c) { return Vec{m.m[0][c], m.m[1][c], m.m[2][c]}; };
    Plan p;
    const Vec right = col(h.pose, 0).unit(), up = col(h.pose, 1).unit(), back = col(h.pose, 2).unit(), ahead = back * -1;
    const Vec eye[2] = {col(EyePose(h, 0), 3), col(EyePose(h, 1), 3)};
    const Vec between = (eye[0] + eye[1]) * 0.5;
    Rect seen[2];
    double dist = kFarthest;
    for (const world::Draw &d : draws) {
        const float mid[3] = {(d.lo[0] + d.hi[0]) / 2, (d.lo[1] + d.hi[1]) / 2, (d.lo[2] + d.hi[2]) / 2};
        float m[3];
        math34::Apply(d.world, mid, m);
        const double depth = (Vec{m[0], m[1], m[2]} - between).dot(ahead);
        for (int e = 0; e < 2; ++e) {
            Vec c[8];
            for (int i = 0; i < 8; ++i) {
                const float corner[3] = {(i & 1) ? d.hi[0] : d.lo[0], (i & 2) ? d.hi[1] : d.lo[1], (i & 4) ? d.hi[2] : d.lo[2]};
                float w[3];
                math34::Apply(d.world, corner, w);
                const Vec v = Vec{w[0], w[1], w[2]} - eye[e];
                c[i] = {v.dot(right), v.dot(up), v.dot(ahead)};
            }
            const Rect lens{h.raw[e][0] * kMargin, h.raw[e][1] * kMargin, -h.raw[e][3] * kMargin, -h.raw[e][2] * kMargin};
            double nearest;
            const Rect r = Sight(c, lens, nearest);
            // a window is flat, and edge on it's nothing across
            if (nearest > 1e8 || r.x1 < r.x0 || r.y1 < r.y0) continue;
            seen[e].Take(r.x0, r.y0), seen[e].Take(r.x1, r.y1);
            dist = std::min(dist, std::max(depth, nearest));
        }
    }
    dist = std::max(dist, kNearest);
    Rect on;   // the sheet, from the point straight ahead
    for (int e = 0; e < 2; ++e) {
        if (seen[e].x1 < seen[e].x0) continue;
        const Vec off = eye[e] - between;
        const double away = dist - off.dot(ahead), x = off.dot(right), y = off.dot(up);
        on.Take(x + seen[e].x0 * away - kPad, y + seen[e].y0 * away - kPad), on.Take(x + seen[e].x1 * away + kPad, y + seen[e].y1 * away + kPad);
    }
    if (!on.some()) return p;
    p.width = on.x1 - on.x0, p.height = on.y1 - on.y0, p.away = dist;
    p.centre = between + ahead * dist + right * ((on.x0 + on.x1) / 2) + up * ((on.y0 + on.y1) / 2);
    p.right = right, p.up = up, p.out = back;
    p.any = true;
    return p;
}

// An eye's picture, in pixels.
struct Pixels {
    int w = 0, h = 0;
};

// How big to draw a sheet for `sharp` (Head) pixels a tangent, `most` at most each way: a whole
// number of kSteps, and the sheet grown to fit them. It stays the size the last one was drawn at
// (`last`) when that is only a step too big, so it doesn't change back and forth.
inline Pixels Fit(Plan &p, double sharp, int most, const Pixels &last) {
    const double perMetre = std::min(sharp / p.away, most / std::max(p.width, p.height));
    const auto size = [&](double metres, int was) {
        const int need = std::min(int(std::ceil(metres * perMetre / kStep - 1e-6)) * kStep, most);
        return was - need == kStep ? was : need;
    };
    const Pixels px{size(p.width, last.w), size(p.height, last.h)};
    p.width = px.w / perMetre, p.height = px.h / perMetre;
    return px;
}

// A square sheet (pictures).
inline void Square(Plan &p) { p.width = p.height = std::max(p.width, p.height); }

}  // namespace sheetplan
