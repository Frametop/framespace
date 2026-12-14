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
    // Premultiply clip * d.world into columns c0..c3, then step across the 8 box corners.
    const float *m = d.world.m;
    float c0[4], c1[4], c2[4], c3[4];
    for (int r = 0; r < 4; ++r) {
        const float k0 = clip.m[r], k1 = clip.m[4 + r], k2 = clip.m[8 + r], k3 = clip.m[12 + r];
        c0[r] = k0 * m[0] + k1 * m[4] + k2 * m[8];
        c1[r] = k0 * m[1] + k1 * m[5] + k2 * m[9];
        c2[r] = k0 * m[2] + k1 * m[6] + k2 * m[10];
        c3[r] = k0 * m[3] + k1 * m[7] + k2 * m[11] + k3;
    }
    const float sx = d.hi[0] - d.lo[0], sy = d.hi[1] - d.lo[1], sz = d.hi[2] - d.lo[2];
    float base[4], dx[4], dy[4], dz[4];
    for (int r = 0; r < 4; ++r) {
        base[r] = c3[r] + c0[r] * d.lo[0] + c1[r] * d.lo[1] + c2[r] * d.lo[2];
        dx[r] = c0[r] * sx;
        dy[r] = c1[r] * sy;
        dz[r] = c2[r] * sz;
    }
    unsigned out = 0x3fu;
    for (int i = 0; i < 8 && out; ++i) {
        const float px = base[0] + ((i & 1) ? dx[0] : 0.f) + ((i & 2) ? dy[0] : 0.f) + ((i & 4) ? dz[0] : 0.f);
        const float py = base[1] + ((i & 1) ? dx[1] : 0.f) + ((i & 2) ? dy[1] : 0.f) + ((i & 4) ? dz[1] : 0.f);
        const float pz = base[2] + ((i & 1) ? dx[2] : 0.f) + ((i & 2) ? dy[2] : 0.f) + ((i & 4) ? dz[2] : 0.f);
        const float pw = base[3] + ((i & 1) ? dx[3] : 0.f) + ((i & 2) ? dy[3] : 0.f) + ((i & 4) ? dz[3] : 0.f);
        unsigned m6 = 0;
        if (px > pw) m6 |= 1u;
        if (-px > pw) m6 |= 2u;
        if (py > pw) m6 |= 4u;
        if (-py > pw) m6 |= 8u;
        if (pz > pw) m6 |= 16u;
        if (-pz > pw) m6 |= 32u;
        out &= m6;
    }
    return out != 0;
}

enum class Where { kInside, kAcross, kOutside };

// A thing against its scene's bounds.
Where InScene(const world::Draw &d) {
    if (d.clipState == 1) return Where::kInside;
    if (d.clipState == 2) return Where::kAcross;
    if (d.clipState == 3) return Where::kOutside;
    if (d.clipLo[0] <= -1e29f) return Where::kInside;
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

float Away(const float a[3], const float b[3]) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

}  // namespace

std::vector<Item> For(const std::vector<world::Draw> &draws, const viewmath::Mat4 &clip, const float eye[3]) {
    std::vector<Item> items;
    items.reserve(draws.size());
    for (const world::Draw &d : draws) {
        const Where where = InScene(d);
        if (where == Where::kOutside) continue;
        if (OutOfSight(d, clip)) continue;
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
