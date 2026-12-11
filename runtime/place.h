// Where an app's new scene opens (world::Placer, through admin::PlaceAhead): in front of the
// viewer, level, its front (+z) toward them, a window near eye height and a volume a little lower,
// and near enough to touch: a window's glass (at the back of its box) as near as it can be without
// being wider than they can take in.
// When scenes already stand there it goes beside them, along the arc around the viewer, the
// nearer side first and the right on a tie, the way visionOS opens a new window next to the ones
// open. Header only.
#pragma once

#include "../lib/draw/vec.h"
#include "math34.h"
#include "world.h"

#include <cmath>
#include <cstdint>
#include <vector>

namespace place {

using avatar::Vec;

constexpr double kGap = 0.04;     // radians between two scenes side by side
constexpr double kStep = 0.02;    // radians a try moves the new scene along the arc
constexpr double kReach = 0.6, kFar = 1.1;   // how far the glass is from the eyes: in reach, or further for a wide window
constexpr double kWide = 0.64;               // half as wide as this times as far off as it is, at most (65 degrees across)
constexpr double kClear = 0.2;               // and nothing nearer the eyes than this
constexpr int kTries = 80;        // each way: up to 1.6 rad (about 90 degrees) aside

// Eyes at `between` looking along `ahead`; `size` the new scene's width, height and depth.
inline math34::M Ahead(const Vec &between, const Vec &ahead, uint32_t kind, const float size[3], const std::vector<world::Placed> &taken) {
    Vec level{ahead.x, 0, ahead.z};
    level = level.norm() > 1e-3 ? level.unit() : Vec{0, 0, -1};
    if (kind == FT_IMMERSIVE)   // round the viewer, on the floor beneath them
        return math34::YawAt(std::atan2(level.x, level.z) + M_PI, 1, between.x, 0, between.z);
    const double deep = size[2] / 2;
    const double glass = std::fmax(std::fmin(std::fmax(kReach, size[0] / 2 / kWide), kFar), 2 * deep + kClear);
    const double away = kind == FT_WINDOW ? glass - deep : std::fmax(std::fmin(kReach + deep, 1.0), deep + kClear);
    const double y = between.y - (kind == FT_WINDOW ? 0.1 : 0.25);
    const double half = std::atan2(size[0] / 2, kind == FT_WINDOW ? glass : away), tall = size[1] / 2;
    // where it stands turned `t` round the viewer (positive: to their left)
    auto spot = [&](double t) {
        const double c = std::cos(t), s = std::sin(t);
        return Vec{between.x + (level.x * c + level.z * s) * away, y, between.z + (-level.x * s + level.z * c) * away};
    };
    auto bearing = [&](const Vec &p) { return std::atan2(-(p.x - between.x), -(p.z - between.z)); };
    auto clear = [&](double t) {
        const Vec at = spot(t);
        for (const auto &p : taken) {
            if (p.kind == FT_IMMERSIVE) continue;   // it's all round them
            float mid[3] = {(p.lo[0] + p.hi[0]) / 2, (p.lo[1] + p.hi[1]) / 2, p.kind == FT_WINDOW ? p.lo[2] : (p.lo[2] + p.hi[2]) / 2}, c[3];
            math34::Apply(p.pose, mid, c);
            const double scale = std::hypot(p.pose.m[0], p.pose.m[4], p.pose.m[8]);
            const double w = (p.hi[0] - p.lo[0]) / 2 * scale, h = (p.hi[1] - p.lo[1]) / 2 * scale;
            if (std::fabs(c[1] - at.y) >= h + tall) continue;   // above or below it
            const Vec other{c[0], c[1], c[2]};
            const double d = std::max(0.1, std::hypot(other.x - between.x, other.z - between.z));
            double apart = std::fabs(bearing(other) - bearing(at));
            apart = std::fmin(apart, 2 * M_PI - apart);
            if (apart < half + std::atan2(w, d) + kGap) return false;
        }
        return true;
    };
    double turn = 0;
    for (int k = 0; k <= kTries; ++k) {
        if (clear(-k * kStep)) { turn = -k * kStep; break; }
        if (k && clear(k * kStep)) { turn = k * kStep; break; }
    }
    const Vec at = spot(turn);
    const double yaw = std::atan2(-(between.x - at.x), -(between.z - at.z)) + M_PI;   // its front toward the viewer
    return math34::YawAt(yaw, 1, at.x, at.y, at.z);
}

}  // namespace place
