// A stereo window facing the gaze at the fixation depth. Keep its transform
// fixed until either eye runs out of guard space. Only the per-eye frusta
// change each draw. It used to lie flat on the room sheet, which missed every
// look at a grazing angle to that sheet or past its edge: 36% of steered
// pictures in a FishSlop AR session, whose sheet tilts toward the floor.
#pragma once

#include "eyemath.h"
#include <cstdio>
#include <string>

namespace inset {
using avatar::Vec;
using sheetplan::Head;
using sheetplan::Plan;
// 1536 at the 1203 px/tan target spans about 64 degrees, so the eyes can
// roam further before the window moves (1024 x 896 before 2026-12-13).
constexpr int width = 1536, height = 1344, feather = 64;
// Samples a pixel. The window draws at about 1.6 times the panel's
// sharpness already, so 4 (until 2026-12-14) cost a third more GPU for edges
// the panel can't show.
constexpr int kSamples = 2;
constexpr double offset = .001; // metres toward the viewer, to sort over the base
// Full detail this far from fixation, in degrees. The Frame's tracker missed
// by about 3 degrees on one uncalibrated wearer, and 4-6 looking down
// (fs-gazecheck); 9 left too little room for that.
constexpr double kCore = 14;
// Where the fade to the base ends, at most, in degrees.
constexpr double kFade = 26;

inline gaze::Pair Forward() { return {{{0,0,-1},{0,0,-1}}}; }

// Intersect both eyes' cones with the same plane. Projecting a midpoint
// alone loses binocular coverage when looking at a nearby object.
inline bool Bounds(const Head &h, const Plan &p, const gaze::Pair &rays, double degrees, sheetplan::Rect &r) {
    const sheetplan::Look look(h);
    const double radius = std::tan(degrees * gaze::kDegree);
    for (int e : {0,1}) {
        const Vec off = look.eye[e]-p.centre;
        const double away = off.dot(p.out);
        if (!(away > .06)) return false;
        const Vec ray = gaze::Rotate(h.pose,rays.dir[e]).unit();
        const Vec right = ray.cross(look.up).unit(), up = right.cross(ray);
        for (int x : {-1,1}) for (int y : {-1,1}) {
            const Vec v = ray + (right*x + up*y)*radius;
            const double into = -v.dot(p.out);
            if (!(into > .1)) return false;
            const Vec point = off + v*(away/into);
            r.Take(point.dot(p.right),point.dot(p.up));
        }
    }
    return true;
}

inline bool Covers(const Head &h, const Plan &p, const gaze::Pair &rays, double degrees) {
    sheetplan::Rect r;
    if (!p.any || !Bounds(h,p,rays,degrees,r)) return false;
    const double w = p.width*(.5-double(feather)/width), t = p.height*(.5-double(feather)/height);
    return r.x0 >= -w && r.x1 <= w && r.y0 >= -t && r.y1 <= t;
}

// The rectangular texture is just a backing store. Express both rays and
// the eye positions in its pixel axes (rows go down). The shader can then
// move the circular region inside a stationary window on every draw.
struct Mask {
    float eye[6]{}, direction[6]{};
    double radius = kFade*gaze::kDegree;

    Mask(const Head &h, const Plan &p, const gaze::Pair &rays) {
        if (!p.any || !(p.width > 0) || !rays.Valid()) { radius = 0; return; }
        const sheetplan::Look look(h);
        const double scale = width/p.width;
        for (int e : {0,1}) {
            const Vec offset = (look.eye[e]-p.centre)*scale;
            const double x = width*.5+offset.dot(p.right);
            const double y = height*.5-offset.dot(p.up);
            const double z = offset.dot(p.out);
            const Vec g = gaze::Rotate(h.pose,rays.dir[e]).unit();
            const Vec ray{g.dot(p.right),-g.dot(p.up),-g.dot(p.out)};
            if (!(z > 0 && ray.z > .1)) { radius = 0; return; }
            eye[3*e] = float(x); eye[3*e+1] = float(y); eye[3*e+2] = float(z);
            direction[3*e] = float(ray.x); direction[3*e+1] = float(ray.y); direction[3*e+2] = float(ray.z);

            // Angular distance to each side plane through this eye. Use
            // the smaller radius in both eyes and leave a filtering apron.
            for (Vec n : {Vec{z,0,x-2},Vec{-z,0,width-2-x},Vec{0,z,y-2},Vec{0,-z,height-2-y}})
                radius = std::min(radius,std::asin(std::clamp(n.unit().dot(ray),0.,1.)));
        }
    }
    // Leave at least two fifths of the radius for the fade.
    double core() const { return std::min(kCore*gaze::kDegree,radius*.6); }
};

inline double Density(const Head &h, const Plan &p, const gaze::Pair &rays) {
    // Shorter axis of the local angular footprint, worse eye.
    const sheetplan::Look look(h);
    double low = 1e9;
    for (int e : {0,1}) {
        const double into = -gaze::Rotate(h.pose,rays.dir[e]).dot(p.out);
        if (!(into > .1)) return 0;
        low = std::min(low,(look.eye[e]-p.centre).dot(p.out)*width/(p.width*into));
    }
    return low;
}

inline bool Useful(const Head &h, const Plan &p, int baseWidth) {
    const double away = (sheetplan::Look(h).between-p.centre).dot(p.out)-offset;
    return p.any && baseWidth > 0 && away > .06 &&
           std::clamp(h.sharp,900.,1203.)*p.width > 1.1*baseWidth*away;
}

// Where along the mean gaze the eyes meet: the nearest drawn surface, else
// the sheet, which stands round the content (gaze::Converge).
struct Depth {
    double metres = sheetplan::kFar;
    enum From { None, Box, Sheet } from = None;
};

inline Depth Fixation(const Head &h, const Plan &p, const gaze::Pair &rays, const std::vector<world::Draw> &draws) {
    const sheetplan::Look look(h);
    const Vec ray = gaze::Rotate(h.pose,gaze::Mean(rays));
    const double hit = focus::Distance(look.between,ray,draws,true);
    if (hit < sheetplan::kFar) return {hit,Depth::Box};
    const double into = -ray.dot(p.out), away = (look.between-p.centre).dot(p.out);
    if (p.any && into > .1 && away > 0) return {away/into,Depth::Sheet};
    return {};
}

// Aggregate counts for the status line: where each depth came from, how far
// it was, and how far aiming turned each eye. No rays or places are kept.
struct Fixations {
    unsigned from[3] = {}, metres[5] = {};   // none/box/sheet; under .5, 1, 2, 4 m and beyond
    double turned = 0, most = 0;              // degrees, summed over eyes and pictures, and the largest
    unsigned eyes = 0;

    void Add(const Depth &d, const gaze::Pair &raw, const gaze::Pair &aimed) {
        ++from[d.from];
        if (d.from != Depth::None) {
            int i = 0;
            for (double edge : {.5,1.,2.,4.}) i += d.metres >= edge;
            ++metres[i];
        }
        for (int e : {0,1}) {
            const double a = std::acos(std::clamp(raw.dir[e].dot(aimed.dir[e]),-1.,1.))/gaze::kDegree;
            turned += a, most = std::max(most,a), ++eyes;
        }
    }
    std::string Status() const {
        char out[200];
        std::snprintf(out,sizeof out,", fixation none/box/sheet %u/%u/%u, metres <.5/1/2/4/more %u/%u/%u/%u/%u, eyes turned mean/max %.2f/%.2f deg",
                      from[0],from[1],from[2],metres[0],metres[1],metres[2],metres[3],metres[4],
                      eyes ? turned/eyes : 0.,most);
        return out;
    }
};

// Aggregate rejection counts only. Never retain a rejected gaze ray.
struct Skips {
    unsigned compact = 0, outside = 0, guard = 0, busy = 0, unseen = 0, lost = 0, overlap = 0, behind = 0;
};

// A window `metres` along the mean gaze, facing back along it. Its right
// keeps to the head's, so it doesn't roll as the eyes move.
constexpr double kNearestWindow = .3, kFarthestWindow = 10;
inline Plan Facing(const Head &h, const gaze::Pair &rays, double metres) {
    const sheetplan::Look look(h);
    const Vec way = gaze::Rotate(h.pose,gaze::Mean(rays)).unit();
    const double d = std::clamp(metres,kNearestWindow,kFarthestWindow);
    Plan p;
    p.out = way*-1;
    p.right = look.up.cross(p.out).unit();
    p.up = p.out.cross(p.right);
    p.centre = look.between + way*d;
    p.away = d;
    p.any = p.right.norm() > .5;
    return p;
}

// SteamVR tests overlays against each other by depth as the flat planes they
// are, whatever their sort order (DESIGN.md). So a window behind the base,
// even in part, is hidden there. How much to shrink `w` toward the eyes so
// all four corners stand at least `offset` in front of the base: 1 when they
// already do, 0 when nothing would.
inline double Ahead(const Head &h, const Plan &base, const Plan &w) {
    const Vec between = sheetplan::Look(h).between;
    const double eye = (between-base.centre).dot(base.out);
    if (!(eye > 2*offset)) return 0;
    double k = 1;
    for (double x : {-.5,.5})
        for (double y : {-.5,.5}) {
            const double f = (w.centre+w.right*(x*w.width)+w.up*(y*w.height)-base.centre).dot(base.out);
            if (f < offset) k = std::min(k,(eye-offset)/(eye-f));
        }
    return k;
}

inline Plan Choose(const Head &h, const Plan &base, int baseWidth, const gaze::Pair &rays, const Plan &old,
                   Skips *skips = nullptr, Depth depth = {1.5,Depth::Sheet}) {
    if (!rays.Valid()) { if (skips) ++skips->lost; return {}; }
    if (!Useful(h,base,baseWidth)) { if (skips) ++skips->compact; return {}; }
    // Nothing drawn along the gaze, and the sheet not under it either.
    if (depth.from == Depth::None) { if (skips) ++skips->outside; return {}; }
    const double target = std::clamp(h.sharp,900.,1203.);
    Plan p = Facing(h,rays,depth.metres);
    if (!p.any) { if (skips) ++skips->outside; return {}; }

    // Keep the window while it still holds the gaze with room for the fade,
    // at a depth close enough to keep its sampling near the target, and
    // still in front of the base.
    const auto density = [&](const Plan &w) { return Density(h,w,rays); };
    const bool stable = old.any && Covers(h,old,rays,3) && Ahead(h,base,old) >= 1 &&
        density(old) >= .85*target && density(old) <= 1.25*target &&
        old.away > .67*p.away && old.away < 1.5*p.away;
    if (stable && Mask(h,old,rays).radius >= 20*gaze::kDegree) return old;

    // Keep a fixed aspect ratio for the compositor. Allow the full guard
    // to trade some density for binocular coverage up close.
    const auto size = [&](const Plan &p) -> Plan {
        for (double guard : {kCore,3.}) {
            sheetplan::Rect r;
            if (!Bounds(h,p,rays,guard,r)) continue;
            const double pitch = std::max({p.away/target,(r.x1-r.x0)/(width-2*feather-2),
                                            (r.y1-r.y0)/(height-2*feather-2)});
            if (pitch*900 > p.away*1.01) continue;
            Plan w = p;
            w.width = width*pitch;
            w.height = height*pitch;
            w.centre = p.centre + p.right*((r.x0+r.x1)/2) + p.up*((r.y0+r.y1)/2);
            // Avoid chasing small sample changes with the overlay.
            if (stable && Covers(h,old,rays,guard) &&
                Mask(h,old,rays).radius >= .80*Mask(h,w,rays).radius) return old;
            return w;
        }
        return {};
    };
    // Past the base, stand the window nearer along the gaze until it is all
    // in front. Its pictures are drawn for each eye, so only its size and
    // sampling follow the distance, not what it shows.
    double metres = p.away;
    for (int tries = 0; tries < 4; ++tries) {
        const Plan w = size(Facing(h,rays,metres));
        if (!w.any) break;
        const double k = Ahead(h,base,w);
        if (k >= 1) return w;
        if (!(k > 0) || metres <= kNearestWindow) { if (skips) ++skips->behind; return {}; }
        metres = std::max(kNearestWindow,metres*k*.98);
    }
    if (skips) ++skips->guard;
    return {};
}
} // namespace inset
