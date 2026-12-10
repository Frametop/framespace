// ft-space's grab bar, close button and windows' glass (chrome.h).
#include "chrome.h"

extern "C" {
#include "sdk/Sources/CFTSpace/include/ftspace.h"
}

#include <algorithm>
#include <cmath>
#include <cstring>

namespace chrome {

namespace {

constexpr float kBarWidth = 0.18f, kBarThick = 0.016f;   // visionOS's bar: a short pill under the middle
constexpr float kBelow = 0.04f;                           // its middle, under the scene's box
constexpr float kOut = 0.015f;                            // how far in front of a window's glass
constexpr float kCloseRadius = 0.016f, kCloseGap = 0.05f;
// How much bigger the hit boxes are: both are 5.6 cm tall, 2.5 degrees at arm's length and a bit
// (1.3 m), and stop a centimetre short of the scene's box and of each other.
constexpr float kBarReach = 0.02f, kCloseReach = 0.012f;
constexpr float kGlassCorner = 0.04f;                     // a window's corners
constexpr int kCornerSteps = 8;

world::MeshData FromShape(const fts_shape &s) {
    world::MeshData m;
    m.pos.assign(s.pos, s.pos + s.vertices * 3);
    m.nrm.assign(s.nrm, s.nrm + s.vertices * 3);
    m.uv.assign(s.uv, s.uv + s.vertices * 2);
    m.idx.assign(s.idx, s.idx + s.indices);
    m.parts.push_back({0, s.indices, 0});
    for (int k = 0; k < 3; ++k) m.lo[k] = 1e30f, m.hi[k] = -1e30f;
    for (uint32_t v = 0; v < s.vertices; ++v)
        for (int k = 0; k < 3; ++k) m.lo[k] = std::min(m.lo[k], s.pos[v * 3 + k]), m.hi[k] = std::max(m.hi[k], s.pos[v * 3 + k]);
    return m;
}

uint32_t Make(world::Gpu &gpu, bool bar, uint32_t &count) {
    fts_shape s{};
    if ((bar ? fts_shape_box(&s, kBarWidth, kBarThick, kBarThick) : fts_shape_sphere(&s, kCloseRadius, 16)) != 0) return 0;
    const uint32_t handle = gpu.Mesh(FromShape(s));
    count = s.indices;
    fts_shape_free(&s);
    return handle;
}

// A rounded rectangle `w` x `h` in the xy plane, facing +z: a fan round its middle.
world::MeshData Rounded(float w, float h) {
    const float r = std::min(kGlassCorner, std::min(w, h) / 4);
    world::MeshData m;
    auto vert = [&](float x, float y) {
        m.pos.insert(m.pos.end(), {x, y, 0});
        m.nrm.insert(m.nrm.end(), {0, 0, 1});
        m.uv.insert(m.uv.end(), {x / w + 0.5f, 0.5f - y / h});
    };
    vert(0, 0);
    const float cx[4] = {w / 2 - r, -w / 2 + r, -w / 2 + r, w / 2 - r}, cy[4] = {h / 2 - r, h / 2 - r, -h / 2 + r, -h / 2 + r};
    for (int c = 0; c < 4; ++c)
        for (int i = 0; i <= kCornerSteps; ++i) {
            const float a = float(M_PI / 2) * (float(c) + float(i) / kCornerSteps);   // counter-clockwise from the top right
            vert(cx[c] + r * std::cos(a), cy[c] + r * std::sin(a));
        }
    const uint32_t ring = 4 * (kCornerSteps + 1);
    for (uint32_t i = 0; i < ring; ++i) m.idx.insert(m.idx.end(), {0, 1 + i, 1 + (i + 1) % ring});
    m.parts.push_back({0, uint32_t(m.idx.size()), 0});
    m.lo[0] = -w / 2, m.lo[1] = -h / 2, m.lo[2] = 0, m.hi[0] = w / 2, m.hi[1] = h / 2, m.hi[2] = 0;
    return m;
}

}  // namespace

void Box(const world::Placed &s, Part part, float centre[3], float half[3], bool hit) {
    // under the front of a volume, and a little out from a window's glass
    const float y = s.lo[1] - kBelow, z = s.kind == FT_WINDOW ? std::min(s.hi[2], s.lo[2] + kOut) : s.hi[2];
    const float grow = !hit ? 0 : part == Part::Bar ? kBarReach : kCloseReach;
    if (part == Part::Glass) {   // the window's back
        centre[0] = (s.lo[0] + s.hi[0]) / 2, centre[1] = (s.lo[1] + s.hi[1]) / 2, centre[2] = s.lo[2];
        half[0] = (s.hi[0] - s.lo[0]) / 2, half[1] = (s.hi[1] - s.lo[1]) / 2, half[2] = 0.001f;
    } else if (part == Part::Bar) {
        centre[0] = (s.lo[0] + s.hi[0]) / 2, centre[1] = y, centre[2] = z;
        half[0] = kBarWidth / 2 + grow, half[1] = half[2] = kBarThick / 2 + grow;
    } else {
        centre[0] = (s.lo[0] + s.hi[0]) / 2 - kBarWidth / 2 - kCloseGap, centre[1] = y, centre[2] = z;
        half[0] = half[1] = half[2] = kCloseRadius + grow;
    }
}

void Reach(const world::Placed &s, float lo[3], float hi[3]) {
    for (int k = 0; k < 3; ++k) lo[k] = s.lo[k], hi[k] = s.hi[k];
    if (s.kind == FT_IMMERSIVE) return;   // no chrome
    for (Part part : {Part::Bar, Part::Close}) {
        float c[3], h[3];
        Box(s, part, c, h, true);
        for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], c[k] - h[k]), hi[k] = std::max(hi[k], c[k] + h[k]);
    }
}

const Chrome::Mesh &Chrome::Glass(world::Gpu &gpu, float w, float h) {
    const std::pair<int, int> key{int(std::lround(w * 1000)), int(std::lround(h * 1000))};
    Mesh &m = glass_[key];
    m.used = true;
    if (!m.handle) {
        const world::MeshData d = Rounded(float(key.first) / 1000, float(key.second) / 1000);
        m.handle = gpu.Mesh(d), m.count = uint32_t(d.idx.size());
    }
    return m;
}

void Chrome::AddDraws(world::Gpu &gpu, const std::vector<world::Placed> &scenes, uint64_t hoverApp, uint32_t hoverScene, Part hover,
                      std::vector<world::Draw> &out) {
    if (!bar_) bar_ = Make(gpu, true, barCount_);
    if (!close_) close_ = Make(gpu, false, closeCount_);
    for (auto &g : glass_) g.second.used = false;
    for (const world::Placed &s : scenes) {
        if (s.kind == FT_IMMERSIVE) continue;   // its app closes it
        if (s.kind == FT_WINDOW) {
            float c[3], h[3];
            Box(s, Part::Glass, c, h, false);
            const Mesh &g = Glass(gpu, 2 * h[0], 2 * h[1]);
            if (g.handle) {
                world::Draw d;
                math34::M at;
                at.m[3] = c[0], at.m[7] = c[1], at.m[11] = c[2];
                d.world = math34::Mul(s.pose, at);
                d.mesh = g.handle;
                d.parts.push_back({0, g.count, 0});
                world::Material m;
                m.m.flags = FT_MAT_UNLIT | FT_MAT_BLEND;   // frosted: the room shows through, dimmed
                m.m.base[0] = m.m.base[1] = 0.11f, m.m.base[2] = 0.13f, m.m.base[3] = 0.62f;
                m.m.roughness = 1, m.m.cutoff = 0.5f, m.m.normal_scale = 1;
                d.mats.push_back(m);
                d.InScene(s.pose);
                d.lo[0] = -h[0], d.lo[1] = -h[1], d.lo[2] = 0, d.hi[0] = h[0], d.hi[1] = h[1], d.hi[2] = 0;
                out.push_back(std::move(d));
            }
        }
        for (Part part : {Part::Bar, Part::Close}) {
            const uint32_t mesh = part == Part::Bar ? bar_ : close_;
            if (!mesh) continue;
            float c[3], h[3];
            Box(s, part, c, h, false);
            world::Draw d;
            math34::M at;
            at.m[3] = c[0], at.m[7] = c[1], at.m[11] = c[2];
            d.world = math34::Mul(s.pose, at);
            d.mesh = mesh;
            d.parts.push_back({0, part == Part::Bar ? barCount_ : closeCount_, 0});
            world::Material m;
            m.m.flags = FT_MAT_UNLIT | FT_MAT_BLEND;
            const float grey = part == Part::Bar ? 0.85f : 0.3f;
            m.m.base[0] = m.m.base[1] = m.m.base[2] = grey, m.m.base[3] = 0.8f;
            m.m.roughness = 1, m.m.cutoff = 0.5f, m.m.normal_scale = 1;
            d.mats.push_back(m);
            d.hover = s.app == hoverApp && s.scene == hoverScene && part == hover;
            d.InScene(s.pose);
            for (int k = 0; k < 3; ++k) d.lo[k] = -h[k], d.hi[k] = h[k];
            out.push_back(std::move(d));
        }
    }
    // the sizes no window has now: a window resized, or gone
    for (auto it = glass_.begin(); it != glass_.end();) {
        if (it->second.used) {
            ++it;
            continue;
        }
        if (it->second.handle) gpu.FreeMesh(it->second.handle);
        it = glass_.erase(it);
    }
}

void Chrome::AddDots(world::Gpu &gpu, const std::vector<Dot> &dots, std::vector<world::Draw> &out) {
    if (!dots.empty() && !close_) close_ = Make(gpu, false, closeCount_);
    if (!close_) return;
    for (const Dot &dot : dots) {
        world::Draw d;
        const float k = dot.radius / kCloseRadius;
        d.world = math34::YawAt(0, k, dot.at[0], dot.at[1], dot.at[2]);
        d.mesh = close_;
        d.parts.push_back({0, closeCount_, 0});
        world::Material m;
        m.m.flags = FT_MAT_UNLIT;
        m.m.base[0] = m.m.base[1] = m.m.base[2] = m.m.base[3] = 1;
        m.m.roughness = 1, m.m.cutoff = 0.5f, m.m.normal_scale = 1;
        d.mats.push_back(m);
        for (int a = 0; a < 3; ++a) d.lo[a] = -kCloseRadius, d.hi[a] = kCloseRadius;
        out.push_back(std::move(d));
    }
}

void Chrome::Free(world::Gpu &gpu) {
    if (bar_) gpu.FreeMesh(bar_);
    if (close_) gpu.FreeMesh(close_);
    bar_ = close_ = 0;
    for (auto &g : glass_)
        if (g.second.handle) gpu.FreeMesh(g.second.handle);
    glass_.clear();
}

}  // namespace chrome
