// Where framespace opens an app's new scene (runtime/place.h): straight ahead when nothing is there,
// beside what is, the nearer side first, and not pushed by what stands above or below. No GPU.
#include "../place.h"

#include <cmath>
#include <cstdio>
#include <vector>

using avatar::Vec;

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

static const Vec kEyes{0, 1.6, 0}, kAhead{0, 0, -1};

static world::Placed scene(uint32_t kind, const float size[3], const math34::M &pose) {
    world::Placed p;
    p.kind = kind, p.pose = pose;
    for (int k = 0; k < 3; ++k) p.lo[k] = -size[k] / 2, p.hi[k] = size[k] / 2;
    return p;
}

// Its bearing from the eyes, radians to the left of straight ahead.
static double bearing(const math34::M &m) { return std::atan2(-(m.m[3] - kEyes.x), -(m.m[11] - kEyes.z)); }

// Whether two scenes' boxes overlap as the viewer sees them (by bearing and height).
static bool overlap(const world::Placed &a, const world::Placed &b) {
    auto half = [](const world::Placed &p) {
        return std::atan2((p.hi[0] - p.lo[0]) / 2, std::hypot(p.pose.m[3] - kEyes.x, p.pose.m[11] - kEyes.z));
    };
    const bool level = std::fabs(a.pose.m[7] - b.pose.m[7]) < (a.hi[1] - a.lo[1] + b.hi[1] - b.lo[1]) / 2;
    return level && std::fabs(bearing(a.pose) - bearing(b.pose)) < half(a) + half(b);
}

static bool faces(const math34::M &m) {
    // its front (+z) points at the eyes, level
    const Vec front{m.m[2], m.m[6], m.m[10]}, to{kEyes.x - m.m[3], 0, kEyes.z - m.m[11]};
    return std::fabs(front.y) < 1e-6 && front.unit().dot(to.unit()) > 0.9999;
}

int main() {
    const float window[3] = {0.52f, 0.32f, 0}, volume[3] = {0.6f, 0.6f, 0.6f};
    std::vector<world::Placed> taken;

    const math34::M first = place::Ahead(kEyes, kAhead, FT_WINDOW, window, taken);
    check("the first window opens straight ahead, in reach, a little below the eyes",
          std::fabs(first.m[3]) < 1e-6 && std::fabs(first.m[11] + 0.6) < 1e-6 && std::fabs(first.m[7] - 1.5) < 1e-6);
    check("...facing the viewer", faces(first));
    taken.push_back(scene(FT_WINDOW, window, first));

    const math34::M second = place::Ahead(kEyes, kAhead, FT_VOLUME, volume, taken);
    const world::Placed v = scene(FT_VOLUME, volume, second);
    check("a volume opened next goes beside the window, not over it", !overlap(v, taken[0]));
    check("...to the right on a tie", bearing(second) < 0);
    check("...facing the viewer", faces(second));
    check("...as near as it can: within 10 degrees of touching",
          std::fabs(bearing(second)) < std::atan2(0.26, 0.6) + std::atan2(0.3, 0.9) + place::kGap + 10 * M_PI / 180);
    taken.push_back(v);

    const math34::M third = place::Ahead(kEyes, kAhead, FT_WINDOW, window, taken);
    const world::Placed w = scene(FT_WINDOW, window, third);
    check("a third goes on the free side, clear of both", bearing(third) > 0 && !overlap(w, taken[0]) && !overlap(w, taken[1]));

    // something high above the spot doesn't push a new window aside
    float shelf[3] = {1, 0.1f, 0.1f};
    const std::vector<world::Placed> above{scene(FT_VOLUME, shelf, math34::YawAt(0, 1, 0, 2.5, -0.6))};
    const math34::M under = place::Ahead(kEyes, kAhead, FT_WINDOW, window, above);
    check("what stands well above the spot doesn't move it", std::fabs(under.m[3]) < 1e-6);

    // a deep window's glass is at its back: that's what's in reach; a wide one's further off, up to 1.1 m
    const float deep[3] = {0.52f, 0.32f, 0.4f}, wide[3] = {0.96f, 0.6f, 0.4f}, wall[3] = {3, 1, 0}, hall[3] = {2, 2, 2};
    check("a deep window's glass is in reach", std::fabs(place::Ahead(kEyes, kAhead, FT_WINDOW, deep, {}).m[11] + 0.4) < 1e-6);
    check("a wide one stands back", std::fabs(place::Ahead(kEyes, kAhead, FT_WINDOW, wide, {}).m[11] + 0.75 - 0.2) < 1e-6);
    check("...but not too far", std::fabs(place::Ahead(kEyes, kAhead, FT_WINDOW, wall, {}).m[11] + 1.1) < 1e-6);
    check("and a big volume isn't round the viewer's head", place::Ahead(kEyes, kAhead, FT_VOLUME, hall, {}).m[11] < -1.19);

    // looking to the left, it opens ahead of where they look
    const math34::M left = place::Ahead(kEyes, Vec{-1, -0.3, 0}, FT_WINDOW, window, {});
    check("looking left, it opens on their left, level", left.m[3] < -0.59 && std::fabs(left.m[11]) < 1e-6 && faces(left));

    std::printf(failed ? "%d failed\n" : "all passed\n", failed);
    return failed ? 1 : 0;
}
