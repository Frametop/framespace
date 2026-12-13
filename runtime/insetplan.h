// A stereo window parallel to the room sheet. Keep its transform fixed until
// either eye runs out of guard space. Only the per-eye frusta change each draw.
#pragma once

#include "eyemath.h"

namespace inset {
using avatar::Vec;
using sheetplan::Head;
using sheetplan::Plan;
constexpr int width = 1024, height = 896, feather = 64;
constexpr double offset = .001; // metres toward the viewer, to sort over the base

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

inline Plan Choose(const Head &h, const Plan &base, int baseWidth, const gaze::Pair &rays, const Plan &old) {
    if (!rays.Valid() || !Useful(h,base,baseWidth)) return {};
    Plan p = base;
    p.centre = p.centre + p.out*offset;
    const double away = (sheetplan::Look(h).between-p.centre).dot(p.out);
    const double target = std::clamp(h.sharp,900.,1203.);
    // A moving eye can leave the original aperture completely.
    sheetplan::Rect centre;
    if (!Bounds(h,p,rays,0,centre) || centre.x0 < -base.width/2 || centre.x1 > base.width/2 ||
        centre.y0 < -base.height/2 || centre.y1 > base.height/2) return {};
    if (old.any && (old.out-p.out).norm() < 1e-7 && (old.right-p.right).norm() < 1e-7 && std::abs((old.centre-p.centre).dot(p.out)) < 1e-5 &&
        away*width/old.width >= .85*target && base.width*width > 1.1*old.width*baseWidth && away*width/old.width <= 1.2*target &&
        Covers(h,old,rays,7)) return old;

    // Keep a fixed aspect ratio for the compositor. Allow the full guard
    // to trade some density for binocular coverage on slanted sheets.
    for (double guard : {7.,3.}) {
        sheetplan::Rect r;
        if (!Bounds(h,p,rays,guard,r)) continue;
        const double pitch = std::max({away/target,(r.x1-r.x0)/(width-2*feather-2),
                                        (r.y1-r.y0)/(height-2*feather-2)});
        if (pitch*baseWidth*1.1 >= base.width || pitch*900 > away*1.01) continue;
        p.width = width*pitch;
        p.height = height*pitch;
        p.centre = p.centre + p.right*((r.x0+r.x1)/2) + p.up*((r.y0+r.y1)/2);
        p.away = away;
        return p;
    }
    return {};
}
} // namespace inset
