// What an eye's picture is drawn from (drawlist.h).
#include "drawlist.h"

#include <algorithm>
#include <cmath>

namespace drawlist {

namespace {

// A box's corner, by the bits of its number.
void Corner(const world::Draw &d, int i, float out[3]) {
    for (int k = 0; k < 3; ++k) out[k] = (i >> k & 1) ? d.hi[k] : d.lo[k];
}

// Whether the eye can't see a thing: its box is past one side of the picture, whole.
bool OutOfSight(const world::Draw &d, const viewmath::Mat4 &clip) {
    float at[8][4];
    for (int i = 0; i < 8; ++i) {
        float c[3];
        Corner(d, i, c);
        math34::Apply(d.world, c, c);
        for (int r = 0; r < 4; ++r) at[i][r] = clip.m[r] * c[0] + clip.m[4 + r] * c[1] + clip.m[8 + r] * c[2] + clip.m[12 + r];
    }
    for (int k = 0; k < 3; ++k)
        for (float side : {1.f, -1.f}) {
            bool past = true;
            for (int i = 0; i < 8 && past; ++i) past = side * at[i][k] > at[i][3];
            if (past) return true;
        }
    return false;
}

enum class Where { kInside, kAcross, kOutside };

// A thing against its scene's bounds.
Where InScene(const world::Draw &d) {
    const math34::M in = math34::Mul(d.sceneInverse, d.world);
    bool inside = true;
    int low[3] = {}, high[3] = {};   // corners past each side
    for (int i = 0; i < 8; ++i) {
        float c[3];
        Corner(d, i, c);
        math34::Apply(in, c, c);
        for (int k = 0; k < 3; ++k) {
            if (!(c[k] >= d.clipLo[k])) ++low[k], inside = false;
            if (!(c[k] <= d.clipHi[k])) ++high[k], inside = false;
        }
    }
    if (inside) return Where::kInside;
    for (int k = 0; k < 3; ++k)
        if (low[k] == 8 || high[k] == 8) return Where::kOutside;
    return Where::kAcross;
}

float Away(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

}  // namespace

std::vector<Item> For(const std::vector<world::Draw> &draws, const viewmath::Mat4 &clip, const float eye[3]) {
    std::vector<Item> items;
    for (const world::Draw &d : draws) {
        if (OutOfSight(d, clip)) continue;
        const Where where = InScene(d);
        if (where == Where::kOutside) continue;
        float mid[3] = {(d.lo[0] + d.hi[0]) / 2, (d.lo[1] + d.hi[1]) / 2, (d.lo[2] + d.hi[2]) / 2};
        math34::Apply(d.world, mid, mid);
        const float away = Away(mid, eye);
        // see-through: its scene's distance, and along the way the scene faces (world::Draw::facing)
        float scene = away, depth = away;
        if (d.facing[0] != 0 || d.facing[1] != 0 || d.facing[2] != 0) {
            scene = Away(d.origin, eye), depth = 0;
            for (int k = 0; k < 3; ++k) depth += (eye[k] - mid[k]) * d.facing[k];
            depth = std::fabs(depth);
        }
        for (size_t p = 0; p < d.parts.size(); ++p) {
            const uint32_t flags = d.mats[p].m.flags;
            const bool blend = (flags & FT_MAT_BLEND) || d.opacity < 0.999f;
            items.push_back({&d, p, blend, where != Where::kInside || (flags & FT_MAT_MASK), scene, blend ? depth : away});
        }
    }
    std::stable_sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
        if (a.blend != b.blend) return !a.blend;
        if (!a.blend) return a.away < b.away;
        if (a.scene != b.scene) return a.scene > b.scene;
        return a.away > b.away;
    });
    return items;
}

}  // namespace drawlist
