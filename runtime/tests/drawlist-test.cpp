// What an eye's picture is drawn from (runtime/drawlist.h): what's out of sight or out of its scene
// is left out, what's solid comes first and nearest first, what's see-through farthest first, and
// only what may be cut is drawn the slower way. No GPU.
#include "../drawlist.h"

#include <cstdio>
#include <string>
#include <vector>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

static const float kEye[3] = {0, 1.6f, 0};

// The eye's view: level, along -z, 90 degrees each way.
static viewmath::Mat4 ahead() {
    const avatar::Vec at{kEye[0], kEye[1], kEye[2]};
    return viewmath::Mul(viewmath::Perspective(1.5708, 1, 0.03, 60), viewmath::LookAt(at, at + avatar::Vec{0, 0, -1}, {0, 1, 0}));
}

// A box 20 cm a side, its middle at (x, y, z).
static world::Draw box(uint32_t mesh, float x, float y, float z, uint32_t flags = 0) {
    world::Draw d;
    d.world = math34::YawAt(0, 1, x, y, z);
    d.mesh = mesh;
    for (int k = 0; k < 3; ++k) d.lo[k] = -0.1f, d.hi[k] = 0.1f;
    d.parts.push_back({0, 36, 0});
    world::Material m;
    m.m.flags = flags;
    d.mats.push_back(m);
    return d;
}

static std::string order(const std::vector<world::Draw> &draws) {
    std::string s;
    for (const drawlist::Item &it : drawlist::For(draws, ahead(), kEye)) s += char('0' + it.draw->mesh);
    return s;
}

int main() {
    check("solid: nearest first", order({box(1, 0, 1.6f, -3), box(2, 0, 1.6f, -1), box(3, 0, 1.6f, -2)}) == "231");
    check("see-through: after, farthest first",
          order({box(1, 0, 1.6f, -1, FT_MAT_BLEND), box(2, 0, 1.6f, -3), box(3, 0, 1.6f, -2, FT_MAT_BLEND)}) == "231");
    auto faded = box(1, 0, 1.6f, -1);
    faded.opacity = 0.5f;
    check("faded is see-through", order({faded, box(2, 0, 1.6f, -2)}) == "21");

    check("behind: left out", order({box(1, 0, 1.6f, 1)}).empty());
    check("to a side: left out", order({box(1, 3, 1.6f, -1), box(2, -3, 1.6f, -1)}).empty());
    check("above and below: left out", order({box(1, 0, 4, -1), box(2, 0, -2, -1)}).empty());
    check("partly in sight: kept", order({box(1, 1.05f, 1.6f, -1)}) == "1");
    check("round the eye: kept", order({box(1, 0, 1.6f, 0)}) == "1");
    auto big = box(1, 0, 1.6f, 0);
    big.world = math34::YawAt(0, 100, 0, 1.6f, 0);   // 20 m a side, every corner out of sight but not past one edge
    check("a world round the viewer: kept", order({big}) == "1");

    // a scene a metre a side, 2 m ahead
    const math34::M scene = math34::YawAt(0, 1, 0, 1.6f, -2);
    const float lo[3] = {-0.5f, -0.5f, -0.5f}, hi[3] = {0.5f, 0.5f, 0.5f};
    auto in = [&](float x, uint32_t flags = 0) {
        auto d = box(1, x, 1.6f, -2, flags);
        d.Clip(scene, FT_VOLUME, lo, hi);
        return drawlist::For({d}, ahead(), kEye);
    };
    check("inside its scene: not cut", in(0).size() == 1 && !in(0)[0].cut);
    check("against its scene's side: not cut", in(0.4f).size() == 1 && !in(0.4f)[0].cut);
    check("across its scene's side: cut", in(0.45f).size() == 1 && in(0.45f)[0].cut);
    check("outside its scene: left out", in(0.7f).empty());
    check("cut out by its picture: cut", in(0, FT_MAT_MASK)[0].cut);
    check("in no scene: not cut", !drawlist::For({box(1, 0, 1.6f, -2)}, ahead(), kEye)[0].cut);

    // a window's layers, over its glass in the order they stand whatever their middles' distance
    auto layer = [](uint32_t mesh, float x, float z) {
        auto d = box(mesh, x, 1.6f, -2 + z, FT_MAT_BLEND);
        d.InScene(math34::YawAt(0, 1, 0, 1.6f, -2));
        return d;
    };
    check("layers from back to front", order({layer(3, 0.8f, 0.02f), layer(1, 0, 0), layer(2, 0, 0.01f)}) == "123");

    std::printf(failed ? "%d FAILED\n" : "all ok\n", failed);
    return failed != 0;
}
