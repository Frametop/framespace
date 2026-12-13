// Focus points projected independently into both final eye images. Coordinates here are local to an eye, in its existing GL row order.
#pragma once

#include <array>
#include "sheetplan.h"
#include "../lib/draw/viewmath.h"

namespace focus {

constexpr int kCore = 512, kFeather = 64, kGuard = 2;
constexpr int kTileHeight = kCore + 2 * (kFeather + kGuard);
// Use the 124 spare columns per eye for horizontal eye movements.
// The atlas height and both native text slots stay unchanged.
constexpr int kTileWidth = kTileHeight + 124;
constexpr int kBase = 1280;
struct Centres {
    avatar::Vec at[2];
    Centres() = default;
    Centres(avatar::Vec common) : at{common, common} {}
};

struct Crop {
    int x = 0, y = 0, w = 0, h = 0;
    bool any() const { return w > 0 && h > 0; }
};

// Pressing, picking and focus must not affect each other. Use the nearest
// forward intersection with the app bounds, including non-interactive glass.
inline double Distance(avatar::Vec a, avatar::Vec b, const std::vector<world::Draw> &draws, bool clipped = false) {
    const float origin[] = {float(a.x),float(a.y),float(a.z)};
    const float ray[] = {float(b.x),float(b.y),float(b.z)};
    float best = sheetplan::kFar;
    for (const auto &d : draws) {
        math34::M inv;
        if (!math34::Inverse(d.world, inv)) continue;
        float pos[3], dir[3];
        math34::Apply(inv, origin, pos);
        math34::ApplyDir(inv, ray, dir);
        float lo = 0, hi = best;
        for (int i = 0; i < 3; ++i) {
            if (std::abs(dir[i]) < 1e-8f) {
                if (pos[i] < d.lo[i] || pos[i] > d.hi[i]) hi = -1;
            } else {
                const float u = (d.lo[i] - pos[i]) / dir[i], v = (d.hi[i] - pos[i]) / dir[i];
                lo = std::max(lo, std::min(u, v)), hi = std::min(hi, std::max(u, v));
            }
        }
        if (clipped && lo <= hi) {
            float near[3], local[3];
            for (int i = 0; i < 3; ++i) near[i] = origin[i] + ray[i]*lo;
            math34::Apply(d.sceneInverse,near,local);
            for (int i = 0; i < 3; ++i)
                if (local[i] < d.clipLo[i] || local[i] > d.clipHi[i]) hi = -1;
        }
        if (lo <= hi && lo > sheetplan::kClip) best = lo;
    }
    return best;
}

inline avatar::Vec Target(const sheetplan::Head &h, const std::vector<world::Draw> &draws) {
    const sheetplan::Look look(h);
    const auto best = Distance(look.between,look.ahead,draws);
    return look.between + look.ahead * (best < sheetplan::kFar ? best : 1.);
}

inline Crop Project(const viewmath::Mat4 &clip, int w, int h, const avatar::Vec &point) {
    auto row = [&](int i) {
        const float *m = clip.m + i;
        return m[0]*point.x + m[4]*point.y + m[8]*point.z + m[12];
    };
    const double z = row(3);
    if (!(z > 0) || !std::isfinite(z) || w <= 0 || h <= 0) return {};
    const double x = (row(0)/z+1)*w*.5, y = (row(1)/z+1)*h*.5;
    if (!(x >= 0 && x <= w && y >= 0 && y <= h)) return {};
    const int i = int(std::round(x/16))*16 - kTileWidth/2;
    const int j = int(std::round(y/16))*16 - kTileHeight/2;
    const int left = std::max(0, i), bottom = std::max(0, j);
    return {left, bottom, std::min(w,i+kTileWidth)-left, std::min(h,j+kTileHeight)-bottom};
}

// Looking past the sheet must not remove detail from both eyes. Choose
// one forward-facing draw center that projects into both views. The
// physical sheet center is a last resort when even the boxes straddle it.
inline avatar::Vec OnSheet(const sheetplan::Head &head, const std::vector<world::Draw> &draws,
                           const viewmath::Mat4 &left, const viewmath::Mat4 &right, int w, int h,
                           avatar::Vec target, avatar::Vec centre) {
    auto fits = [&](avatar::Vec p) { return Project(left,w,h,p).any() && Project(right,w,h,p).any(); };
    if (fits(target)) return target;
    const sheetplan::Look look(head);
    double best = 0;
    for (const auto &d : draws) {
        float local[3], room[3];
        for (int i = 0; i < 3; ++i) local[i] = (d.lo[i]+d.hi[i])*.5f;
        math34::Apply(d.world,local,room);
        const avatar::Vec p{room[0],room[1],room[2]};
        const double score = (p-look.between).unit().dot(look.ahead);
        if (score > best && fits(p)) best = score, centre = p;
    }
    return centre;
}

// Remap x and y before perspective division. Preserve depth, winding and
// full-image pixel centres, including at clipped eye boundaries.
inline viewmath::Mat4 Remap(viewmath::Mat4 m, int w, int h, Crop c) {
    if (!c.any()) return m;
    for (int i = 0; i < 16; i += 4) {
        m.m[i] = (w*m.m[i] + (w-2*c.x-c.w)*m.m[i+3])/c.w;
        m.m[i+1] = (h*m.m[i+1] + (h-2*c.y-c.h)*m.m[i+3])/c.h;
    }
    return m;
}

// Avoid shading the large empty margin reserved for head turns. A box
// crossing the eye plane can have unbounded projection, so use the whole
// view in that case. The extra texels cover the base reconstruction filter.
inline Crop Bounds(const viewmath::Mat4 &clip, int w, int h, const world::Draw &d) {
    double left = 1, right = -1, bottom = 1, top = -1;
    for (int i = 0; i < 8; ++i) {
        float v[3];
        for (int k = 0; k < 3; ++k) v[k] = (i & (1 << k)) ? d.hi[k] : d.lo[k];
        math34::Apply(d.world, v, v);
        auto row = [&](int j) {
            const auto *m = clip.m+j;
            return m[0]*v[0] + m[4]*v[1] + m[8]*v[2] + m[12];
        };
        const double z = row(3);
        if (!(z > 0)) return {0,0,w,h};
        const double x = row(0)/z, y = row(1)/z;
        if (!std::isfinite(x) || !std::isfinite(y)) return {0,0,w,h};
        left = std::min(left,x), right = std::max(right,x);
        bottom = std::min(bottom,y), top = std::max(top,y);
    }
    auto pixel = [](double v, int n) { return int((std::clamp(v,-1.,1.)+1)*.5*n); };
    const int x = std::max(0,pixel(left,w)-4), y = std::max(0,pixel(bottom,h)-4);
    return {x,y,std::min(w,pixel(right,w)+5)-x,std::min(h,pixel(top,h)+5)-y};
}

// Keep the empty space above and below each part of a wide scene out of
// the resolve. Disjoint integer columns share exact boundaries in both triangles.
constexpr int kColumns = 16;
inline std::array<Crop, kColumns> Occupied(const viewmath::Mat4 &clip, int w, int h, const std::vector<world::Draw> &draws) {
    std::array<Crop, kColumns> result{};
    for (const auto &draw : draws) {
        const auto box = Bounds(clip,w,h,draw);
        for (int i = 0; i < kColumns; ++i) {
            const int x = std::max(box.x, i*w/kColumns), end = std::min(box.x+box.w, (i+1)*w/kColumns);
            if (x >= end) continue;
            auto &r = result[i];
            if (!r.any()) r = {x,box.y,end-x,box.h};
            else {
                const int left = std::min(x,r.x), bottom = std::min(box.y,r.y);
                r = {left,bottom,std::max(end,r.x+r.w)-left,std::max(box.y+box.h,r.y+r.h)-bottom};
            }
        }
    }
    return result;
}

}  // namespace focus
