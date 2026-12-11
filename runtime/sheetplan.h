// Where framespace's sheet goes (backend.h): a plane facing the head through the middle of what's
// in sight, as big as what the eyes see of every scene, and how many pixels that takes. It's left
// standing there for as long as it'll do (standing.h). Header only, no SteamVR or GPU (the tests
// use it).
#pragma once

#include "../lib/draw/vec.h"
#include "world.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sheetplan {

using avatar::Vec;

constexpr double kNear = 0.03, kFar = 60;         // what's drawn: metres from an eye
constexpr double kMargin = 1.1;                   // the sheet may reach this much past what the eyes see
constexpr double kPad = 0.02;                     // metres round what's drawn, for the edges' smoothing
constexpr double kNearest = 0.8, kFarthest = 4;   // the sheet stands this near or far
constexpr double kClip = 0.05;                    // metres ahead of an eye what's drawn begins to count
constexpr double kWide = 2.3;                     // tangents: a sheet with room to spare takes in things this far off to a side
constexpr double kLittle = 0.02;                  // tangents: anything less across counts as this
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

// A head's axes, and where its eyes are.
struct Look {
    Vec right, up, ahead, eye[2], between;
    // The same eyes, turned to face `way`.
    Look Toward(const Vec &way) const {
        Look l = *this;
        l.ahead = way.unit(), l.right = (right - l.ahead * right.dot(l.ahead)).unit(), l.up = l.right.cross(l.ahead);
        return l;
    }
    explicit Look(const Head &h) {
        auto col = [](const Pose &m, int c) { return Vec{m.m[0][c], m.m[1][c], m.m[2][c]}; };
        right = col(h.pose, 0).unit(), up = col(h.pose, 1).unit(), ahead = col(h.pose, 2).unit() * -1;
        for (int e = 0; e < 2; ++e) eye[e] = col(EyePose(h, e), 3);
        between = (eye[0] + eye[1]) * 0.5;
    }
};

// What an eye's lens takes in, and `margin` times that, in tangents.
inline Rect Lens(const Head &h, int e, double margin) {
    return {h.raw[e][0] * margin, h.raw[e][1] * margin, -h.raw[e][3] * margin, -h.raw[e][2] * margin};
}

// What an eye sees of a box, in tangents, no more than `lens` takes in, as the points it's
// between: where the box's corners are, and where its edges come out from behind the eye.
struct Sight {
    Vec at[32];   // z: how far ahead
    int count = 0;
    Rect box;
    double nearest = 1e9;

    Sight(const world::Draw &d, const Look &look, int e, const Rect &lens) {
        Vec c[8];   // the corners, the bits of their number: x, y, z; right of, above and ahead of the eye
        for (int i = 0; i < 8; ++i) {
            const float corner[3] = {(i & 1) ? d.hi[0] : d.lo[0], (i & 2) ? d.hi[1] : d.lo[1], (i & 4) ? d.hi[2] : d.lo[2]};
            float w[3];
            math34::Apply(d.world, corner, w);
            const Vec v = Vec{w[0], w[1], w[2]} - look.eye[e];
            c[i] = {v.dot(look.right), v.dot(look.up), v.dot(look.ahead)};
        }
        for (int a = 0; a < 8; ++a) {
            if (c[a].z >= kClip) Take(c[a]);
            for (int bit = 1; bit < 8; bit <<= 1) {
                const Vec &p = c[a], &q = c[a | bit];
                if ((a & bit) || (p.z >= kClip) == (q.z >= kClip)) continue;
                Vec edge = p + (q - p) * ((kClip - p.z) / (q.z - p.z));
                edge.z = kClip;
                Take(edge);
            }
        }
        box.x0 = std::max(box.x0, lens.x0), box.x1 = std::min(box.x1, lens.x1), box.y0 = std::max(box.y0, lens.y0), box.y1 = std::min(box.y1, lens.y1);
        for (int i = 0; i < count; ++i) at[i].x = std::min(std::max(at[i].x, lens.x0), lens.x1), at[i].y = std::min(std::max(at[i].y, lens.y0), lens.y1);
    }
    // (a window is flat, and edge on it's nothing across)
    bool some() const { return nearest < 1e8 && box.x1 >= box.x0 && box.y1 >= box.y0; }

private:
    void Take(const Vec &p) {
        at[count++] = {p.x / p.z, p.y / p.z, p.z};
        box.Take(p.x / p.z, p.y / p.z), nearest = std::min(nearest, p.z);
    }
};

// Room to spare.
struct Spare {
    bool wide = false;       // what's out of sight but near it's taken in too, as far as kWide, so the head can turn to it
    double grow = 0;         // how much wider and taller than that, in parts of it...
    double least = 0;        // ...and tangents, at least
};

// The way to the middle of what's within kWide of straight ahead.
inline Vec Aim(const Look &look, const std::vector<world::Draw> &draws) {
    const Rect wide{-kWide, kWide, -kWide, kWide};
    Rect all;
    for (const world::Draw &d : draws) {
        const Sight s(d, look, 0, wide);
        if (s.some()) all.Take(s.box.x0, s.box.y0), all.Take(s.box.x1, s.box.y1);
    }
    if (all.x1 < all.x0) return look.ahead;
    const auto mid = [](double a, double b) { return std::tan((std::atan(a) + std::atan(b)) / 2); };
    return look.ahead + look.right * mid(all.x0, all.x1) + look.up * mid(all.y0, all.y1);
}

inline Plan Place(const Head &h, const std::vector<world::Draw> &draws, const Spare &spare = {}) {
    Plan p;
    const Look straight(h), look = spare.wide ? straight.Toward(Aim(straight, draws)) : straight;
    const auto takes = [&](int e) { return spare.wide ? Rect{-kWide, kWide, -kWide, kWide} : Lens(h, e, kMargin); };
    const Vec &right = look.right, &up = look.up, &ahead = look.ahead, &between = look.between;
    Rect seen[2];
    // How far off: the middle of how far off what's seen is, the bigger things counting for more.
    // A picture is drawn for where the eyes will be, and where they turn out to be somewhere else
    // a thing is seen to shift by that much times the difference between one over its distance and
    // one over the sheet's. So it's one over the distance that's averaged.
    double weight = 0, near = 0;
    for (const world::Draw &d : draws) {
        const float mid[3] = {(d.lo[0] + d.hi[0]) / 2, (d.lo[1] + d.hi[1]) / 2, (d.lo[2] + d.hi[2]) / 2};
        float m[3];
        math34::Apply(d.world, mid, m);
        const double depth = (Vec{m[0], m[1], m[2]} - between).dot(ahead);
        for (int e = 0; e < 2; ++e) {
            const Sight s(d, look, e, takes(e));
            if (!s.some()) continue;
            seen[e].Take(s.box.x0, s.box.y0), seen[e].Take(s.box.x1, s.box.y1);
            if (s.nearest <= kClip && depth < kNearest) continue;   // it's all round the viewer, at no one distance
            const double much = std::sqrt(std::max(s.box.x1 - s.box.x0, kLittle) * std::max(s.box.y1 - s.box.y0, kLittle));
            weight += much, near += much / std::min(std::max({depth, s.nearest, kNearest}), kFarthest);
        }
    }
    const double dist = weight > 0 ? weight / near : kNearest;
    Rect on, most;   // the sheet, from the point straight ahead, and what the lenses take in there
    for (int e = 0; e < 2; ++e) {
        if (seen[e].x1 < seen[e].x0) continue;
        const Vec off = look.eye[e] - between;
        const double away = dist - off.dot(ahead), x = off.dot(right), y = off.dot(up);
        on.Take(x + seen[e].x0 * away - kPad, y + seen[e].y0 * away - kPad), on.Take(x + seen[e].x1 * away + kPad, y + seen[e].y1 * away + kPad);
        const Rect lens = takes(e);
        most.Take(x + lens.x0 * away - kPad, y + lens.y0 * away - kPad), most.Take(x + lens.x1 * away + kPad, y + lens.y1 * away + kPad);
    }
    if (!on.some()) return p;
    const double gx = std::max((on.x1 - on.x0) * spare.grow / 2, spare.least * dist), gy = std::max((on.y1 - on.y0) * spare.grow / 2, spare.least * dist);
    on.x0 = std::max(on.x0 - gx, most.x0), on.x1 = std::min(on.x1 + gx, most.x1), on.y0 = std::max(on.y0 - gy, most.y0), on.y1 = std::min(on.y1 + gy, most.y1);
    p.width = on.x1 - on.x0, p.height = on.y1 - on.y0, p.away = dist;
    p.centre = between + ahead * dist + right * ((on.x0 + on.x1) / 2) + up * ((on.y0 + on.y1) / 2);
    p.right = right, p.up = up, p.out = ahead * -1;
    p.any = true;
    return p;
}

// An eye's picture, in pixels.
struct Pixels {
    int w = 0, h = 0;
};

// How big to draw a sheet for `sharp` (Head) pixels a tangent, `most` at most each way: a whole
// number of kSteps, and the sheet grown to fit them.
inline Pixels Fit(Plan &p, double sharp, int most) {
    const double perMetre = std::min(sharp / p.away, most / std::max(p.width, p.height));
    const auto size = [&](double metres) { return std::min(int(std::ceil(metres * perMetre / kStep - 1e-6)) * kStep, most); };
    const Pixels px{size(p.width), size(p.height)};
    p.width = px.w / perMetre, p.height = px.h / perMetre;
    return px;
}

// A square sheet (pictures).
inline void Square(Plan &p) { p.width = p.height = std::max(p.width, p.height); }

}  // namespace sheetplan
