// framespace's hands (touch.h, reach.h, fingers.h): a window with a row of flat buttons and a ball in
// front of it, and hands that poke, push, slide, rest, type and pinch. Every fingertip presses what
// it goes into, one press a poke however quick, only through a button's front, and never a thing it
// only passes behind or already was in; a palm presses with no finger; a hand out of sight or
// typing taps nothing; what's about to be touched rises to the finger; a pinch carries a scene by
// its bar; and a hand at something has no laser.
#include "../fingers.h"
#include "../input.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int failures = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c), ++failures; \
    } while (0)

static bool Near(float a, float b, float tol = 1e-3f) { return std::fabs(a - b) < tol; }

struct NoGpu : world::Gpu {
    uint32_t Mesh(const world::MeshData &) override { return 1; }
    uint32_t Texture(const world::TextureData &) override { return 1; }
    void FreeMesh(uint32_t) override {}
    void FreeTexture(uint32_t) override {}
};

// A window at (0, 1.4, -0.6) facing +z, its glass at z = -0.6, with ten 5 cm buttons 6 cm apart
// 2 mm in front of it (entities 1 to 10), and a ball of 5 cm (entity 20) 20 cm in front, high up.
constexpr float kFace = -0.598f;
struct Rig {
    NoGpu gpu;
    world::World w{gpu};
    hold::Teller teller{w};
    touch::Touching on{teller};
    world::App *app = &w.Join();
    std::vector<world::Target> targets;
    std::vector<world::Placed> scenes;
    std::vector<glow::On> lit;
    fingers::Fingers hands;
    uint64_t sighting = 0;

    Rig() {
        world::Placed s;
        s.app = app->id(), s.scene = 1, s.kind = FT_WINDOW, s.pose = math34::YawAt(0, 1, 0, 1.4, -0.4);
        s.lo[0] = -0.35f, s.lo[1] = -0.2f, s.lo[2] = -0.2f, s.hi[0] = 0.35f, s.hi[1] = 0.2f, s.hi[2] = 0.2f;
        scenes.push_back(s);
        for (uint32_t b = 1; b <= 10; ++b) {
            world::Target t = Target(b, X(b), 1.4f, kFace);
            t.half[0] = t.half[1] = 0.025f, t.half[2] = 0;
            targets.push_back(t);
        }
        world::Target ball = Target(20, 0, 1.55f, -0.4f);
        ball.half[0] = ball.half[1] = ball.half[2] = 0.05f, ball.shape = FT_IN_ROUND;
        targets.push_back(ball);
    }
    ~Rig() { w.Clear(); }
    static float X(uint32_t b) { return (float(b) - 5.5f) * 0.06f; }
    world::Target Target(uint32_t entity, float x, float y, float z) {
        world::Target t;
        t.world = math34::YawAt(0, 1, x, y, z), t.scenePose = scenes[0].pose;
        for (int k = 0; k < 3; ++k) t.centre[k] = 0;
        t.app = app->id(), t.scene = 1, t.entity = t.lights = entity, t.input = true;
        world::Bounds(FT_WINDOW, scenes[0].lo, scenes[0].hi, t.clipLo, t.clipHi);
        return t;
    }
    void Tick(const std::vector<touch::Touch> &t, const std::vector<touch::Pinch> &p = {}, double dt = 1.0 / 60) {
        lit.clear();
        on.Tick(t, p, targets, scenes, nullptr, dt, lit);
    }
    // What the app heard: "press 3, tap 3".
    std::string Heard() {
        std::string out;
        for (const auto &packet : app->Out()) {
            ft_head head;
            std::memcpy(&head, packet.data(), sizeof head);
            if (head.type != FT_EV_EVENT) continue;
            ft_ev_event e{};
            std::memcpy(&e, packet.data() + sizeof head, offsetof(ft_ev_event, device));
            const char *names[] = {"?", "tap", "begin", "change", "end", "press", "release"};
            const char *name = e.kind == FT_TAP ? names[1] : e.kind == FT_DRAG_BEGIN ? names[2] : e.kind == FT_DRAG_CHANGE ? names[3]
                             : e.kind == FT_DRAG_END ? names[4] : e.kind == FT_PRESS ? names[5] : e.kind == FT_RELEASE ? names[6] : names[0];
            out += (out.empty() ? "" : ", ") + std::string(name) + " " + std::to_string(e.entity);
        }
        app->Out().clear();
        return out;
    }
};

static const float kIn[3] = {0, 0, -1}, kUp[3] = {0, 1, 0};

static touch::Touch Tip(uint32_t id, float x, float y, float z, float fromZ, const float points[3] = kIn) {
    touch::Touch t;
    t.id = id, t.hand = 1, t.moved = true;
    t.tip[0] = t.from[0] = x, t.tip[1] = t.from[1] = y, t.tip[2] = z, t.from[2] = fromZ;
    std::memcpy(t.points, points, sizeof t.points);
    return t;
}

// A flat hand, its fingers pointing along -z, the index at `x`, and every fingertip at `z`.
static fingers::Hand Flat(float x, float y, float z, bool right = true, uint32_t id = 5) {
    fingers::Hand h;
    h.id = id, h.right = right;
    for (int i = 0; i < 21; ++i) h.p[i][0] = x, h.p[i][1] = y - 0.05f, h.p[i][2] = z + 0.18f;
    for (int f = 0; f < 5; ++f)
        for (int j = 1; j <= 4; ++j) {
            float *p = h.p[f * 4 + j];
            p[0] = x + 0.06f * float(f - 1) * (right ? 1 : -1), p[1] = y, p[2] = z + 0.025f * float(4 - j);
        }
    return h;
}

static void TestEveryFinger() {
    // both hands' ten fingers on ten buttons at once: ten presses, and ten taps as they come out
    Rig r;
    const bool none[2] = {false, false};
    auto both = [&](float z) {
        // right: thumb on 5 to little on 9..., left: the rest
        std::vector<fingers::Hand> h = {Flat(Rig::X(7), 1.4f, z, true, 1), Flat(Rig::X(4), 1.4f, z, false, 2)};
        r.hands.Tick(h, ++r.sighting, none);
        r.Tick(r.hands.touches());
    };
    for (float z : {-0.50f, -0.56f, -0.61f}) both(z);
    std::string heard = r.Heard();
    for (int b = 1; b <= 10; ++b) CHECK(heard.find("press " + std::to_string(b)) != std::string::npos);
    CHECK(heard.find("tap") == std::string::npos);
    for (float z : {-0.60f, -0.56f, -0.50f}) both(z);
    heard = r.Heard();
    for (int b = 1; b <= 10; ++b) CHECK(heard.find("tap " + std::to_string(b)) != std::string::npos);
}

static void TestPokes() {
    Rig r;
    const float x = Rig::X(3);
    // 4 cm through it and back between two sightings each: a poke at 2.4 m/s
    r.Tick({Tip(1, x, 1.4f, -0.62f, -0.56f)});
    r.Tick({Tip(1, x, 1.4f, -0.56f, -0.62f)});
    CHECK(r.Heard() == "press 3, release 3, tap 3");
    // in slowly, trembling at the face by a millimetre: one press
    float was = -0.57f;
    for (float z : {-0.580f, -0.590f, -0.5935f, -0.5945f, -0.5932f, -0.5942f, -0.5936f, -0.600f, -0.590f, -0.57f}) r.Tick({Tip(1, x, 1.4f, z, was)}), was = z;
    CHECK(r.Heard() == "press 3, release 3, tap 3");
    // pushed 5 cm past it, deeper than a drag: still a tap
    r.Tick({Tip(1, x, 1.4f, -0.60f, -0.55f)}), r.Tick({Tip(1, x, 1.4f, -0.65f, -0.60f)}), r.Tick({Tip(1, x, 1.4f, -0.55f, -0.65f)});
    CHECK(r.Heard() == "press 3, release 3, tap 3");
    // between two buttons, and past the window's edge: nothing
    r.Tick({Tip(1, x + 0.03f, 1.4f, -0.62f, -0.56f)}), r.Tick({Tip(1, x, 1.8f, -0.62f, -0.56f)});
    CHECK(r.Heard().empty());
    // from behind, sideways behind the face, or first seen there: nothing
    r.Tick({Tip(1, x, 1.4f, -0.56f, -0.62f)});
    touch::Touch slide = Tip(2, x, 1.4f, -0.62f, -0.62f);
    slide.from[0] = Rig::X(2) + 0.03f;
    r.Tick({slide}), r.Tick({Tip(3, x, 1.4f, -0.60f, -0.60f)});
    CHECK(r.Heard().empty());
    // a finger pointing up the face, or curled back, doesn't press
    const float back[3] = {0, 0, 1};
    r.Tick({Tip(1, x, 1.4f, -0.62f, -0.56f, kUp)}), r.Tick({Tip(2, x, 1.4f, -0.62f, -0.56f, back)});
    CHECK(r.Heard().empty());
    // two fingers on one button are one press
    r.Tick({Tip(1, x - 0.01f, 1.4f, -0.61f, -0.57f), Tip(2, x + 0.01f, 1.4f, -0.61f, -0.57f)});
    r.Tick({Tip(1, x - 0.01f, 1.4f, -0.55f, -0.61f), Tip(2, x + 0.01f, 1.4f, -0.55f, -0.61f)});
    CHECK(r.Heard() == "press 3, release 3, tap 3");
    // along the face is a drag, in its plane
    r.Tick({Tip(1, x, 1.4f, -0.61f, -0.57f)});
    r.Tick({Tip(1, x + 0.02f, 1.4f, -0.63f, -0.61f)});
    r.Tick({Tip(1, x + 0.02f, 1.4f, -0.55f, -0.63f)});
    CHECK(r.Heard() == "press 3, begin 3, change 3, release 3, end 3");
    // the ball is pressed from any side
    touch::Touch side = Tip(1, 0.045f, 1.55f, -0.4f, -0.4f, kUp);
    side.from[0] = 0.09f;
    r.Tick({side});
    side.from[0] = 0.045f, side.tip[0] = 0.09f;
    r.Tick({side});
    CHECK(r.Heard() == "press 20, release 20, tap 20");
}

static void TestHandsGo() {
    Rig r;
    const float x = Rig::X(3);
    // out of sight for two frames, and back: still the one press
    r.Tick({Tip(1, x, 1.4f, -0.61f, -0.57f)});
    r.Tick({}), r.Tick({});
    r.Tick({Tip(1, x, 1.4f, -0.61f, -0.61f)}), r.Tick({Tip(1, x, 1.4f, -0.55f, -0.61f)});
    CHECK(r.Heard() == "press 3, release 3, tap 3");
    // gone for good: let go, and nothing tapped
    r.Tick({Tip(1, x, 1.4f, -0.61f, -0.57f)});
    r.Tick({}, {}, 0.2);
    CHECK(r.Heard() == "press 3, release 3");
    // a hand typing on a real keyboard touches nothing, and lets go of what it was on
    const bool none[2] = {false, false}, right[2] = {false, true};
    std::vector<fingers::Hand> far = {Flat(x, 1.4f, -0.5f)}, in = {Flat(x, 1.4f, -0.61f)};
    r.hands.Tick(far, 1, right), r.Tick(r.hands.touches());
    r.hands.Tick(in, 2, right), r.Tick(r.hands.touches());
    CHECK(r.hands.touches().empty() && r.Heard().empty());
    r.hands.Tick(far, 3, none), r.hands.Tick(in, 4, none);
    r.Tick(r.hands.touches());
    CHECK(r.Heard().find("press 3") != std::string::npos);
    r.hands.Tick(in, 5, right), r.Tick(r.hands.touches(), {}, 0.2);
    CHECK(r.Heard().find("tap") == std::string::npos);
    // between two sightings nothing has moved, and a hand that jumps hasn't swept what's between
    r.hands.Tick(far, 6, none), r.hands.Tick(far, 6, none);
    for (const touch::Touch &t : r.hands.touches()) CHECK(std::memcmp(t.tip, t.from, sizeof t.tip) == 0);
    std::vector<fingers::Hand> away = {Flat(x, 1.4f, -0.9f)};
    r.hands.Tick(away, 7, none);
    for (const touch::Touch &t : r.hands.touches()) CHECK(std::memcmp(t.tip, t.from, sizeof t.tip) == 0);
}

static void TestPalm() {
    // a right hand held up flat, its palm toward the window: the fingertips point up, the palm presses
    Rig r;
    const bool none[2] = {false, false};
    auto hand = [](float z) {
        fingers::Hand h;
        h.id = 9, h.right = true;
        for (int i = 0; i < 21; ++i) h.p[i][0] = Rig::X(3), h.p[i][1] = 1.4f, h.p[i][2] = z;
        h.p[0][1] = 1.36f;
        const float x[5] = {-0.05f, -0.03f, 0, 0.02f, 0.04f};   // seen from behind its back: thumb on the left
        for (int f = 0; f < 5; ++f)
            for (int j = 1; j <= 4; ++j) h.p[f * 4 + j][0] += x[f], h.p[f * 4 + j][1] = 1.41f + 0.03f * float(j - 1);
        return std::vector<fingers::Hand>{h};
    };
    for (float z : {-0.5f, -0.55f, -0.595f}) r.hands.Tick(hand(z), ++r.sighting, none), r.Tick(r.hands.touches());
    for (float z : {-0.55f, -0.5f}) r.hands.Tick(hand(z), ++r.sighting, none), r.Tick(r.hands.touches());
    CHECK(r.Heard() == "press 3, release 3, tap 3");
}

static void TestRises() {
    Rig r;
    const float x = Rig::X(3);
    r.Tick({Tip(1, x, 1.4f, -0.50f, -0.50f)});
    CHECK(r.lit.empty());
    r.Tick({Tip(1, x, 1.4f, -0.57f, -0.57f)});   // 28 mm off: all the way up
    CHECK(r.lit.size() == 1 && r.lit[0].thing.lights == 3 && !r.lit[0].pressed && Near(r.lit[0].raise, 0.008f) && Near(r.lit[0].out[2], 1) && Near(r.lit[0].at[2], kFace));
    r.Tick({Tip(1, x, 1.4f, -0.593f, -0.57f)});  // 5 mm off: pushed down to it
    CHECK(r.lit.size() == 1 && !r.lit[0].pressed && Near(r.lit[0].raise, 0.005f, 2e-4f));
    r.Tick({Tip(1, x, 1.4f, -0.600f, -0.593f)});  // in: all the way down
    CHECK(r.lit.size() == 1 && r.lit[0].pressed && Near(r.lit[0].raise, 0));
    // and the glow carries it: eased, along the way it faces
    glow::Glow g;
    glow::On o;
    o.thing.app = 1, o.thing.scene = 1, o.thing.lights = 3, o.raise = 0.008f, o.out[2] = 1;
    for (int i = 0; i < 30; ++i) g.Tick({o}, 0.01);
    std::vector<world::Draw> d(1);
    d[0].app = 1, d[0].scene = 1, d[0].lights = 3;
    for (int k = 0; k < 3; ++k) d[0].lo[k] = -0.02f, d[0].hi[k] = 0.02f;
    g.Light(d);
    CHECK(Near(d[0].world.m[11], 0.008f, 2e-4f));
    for (int i = 0; i < 60; ++i) g.Tick({}, 0.05);
    d[0].world = math34::M();
    g.Light(d);
    CHECK(Near(d[0].world.m[11], 0));
}

static void TestPinch() {
    Rig r;
    // at the bar (under the window, 1.5 cm in front of its glass): carried, and let go
    touch::Pinch p;
    p.hand = 1, p.at[0] = 0.02f, p.at[1] = 1.16f, p.at[2] = -0.57f, p.down = false;
    r.Tick({}, {p});
    p.down = true;
    r.Tick({}, {p});
    CHECK(r.Heard().empty());
    // a pinch that closes in mid air and drifts onto a button holds nothing
    p.hand = 2, p.at[0] = Rig::X(3), p.at[1] = 1.4f, p.at[2] = -0.45f;
    r.Tick({}, {p});
    p.at[2] = -0.59f;
    r.Tick({}, {p});
    CHECK(r.Heard().empty());
    // one that closes on a button presses it, and lets go as it opens; its fingers don't press it too
    p.down = false;
    r.Tick({}, {p});
    p.down = true;
    r.Tick({Tip(40, Rig::X(3), 1.4f, -0.60f, -0.57f)}, {p});
    p.down = false;
    r.Tick({}, {p});
    CHECK(r.Heard() == "press 3, release 3, tap 3");
    p.down = true;
    r.Tick({}, {p});
    r.on.Cancel();
    r.on.Cancel();
    p.down = false;
    r.Tick({}, {p});
    CHECK(r.Heard() == "press 3, release 3");
}

// Input with a real scene: the bar carries it, and the laser of a hand that's there is off.
static void TestNear() {
    NoGpu gpu;
    world::World w(gpu);
    world::App &app = w.Join();
    world::MeshData m;
    m.pos = {0, 0, 0, 0.1f, 0, 0, 0, 0.1f, 0}, m.nrm = {0, 0, 1, 0, 0, 1, 0, 0, 1}, m.uv = {0, 0, 1, 0, 0, 1}, m.idx = {0, 1, 2};
    m.parts.push_back({0, 3, 0});
    for (int k = 0; k < 3; ++k) m.lo[k] = -0.2f, m.hi[k] = 0.2f;
    ft_material mat{};
    std::string why;
    CHECK(w.Make(app, 1, "Near", m, {mat}, {}, why));
    CHECK(w.Move(app.id(), 1, math34::YawAt(0, 1, 0, 1.4, -0.8)));
    input::Input in(w);
    const float eye[3] = {0, 1.5f, 0};
    in.SetEye(eye);
    const world::Placed s = w.Scenes().at(0);
    float c[3], h[3], bar[3];
    chrome::Box(s, chrome::Part::Bar, c, h, true);
    math34::Apply(s.pose, c, bar);

    auto palm = [](float x, float y, float z) {
        touch::Touch t;
        t.id = 320, t.hand = 10, t.palm = t.moved = true;
        const float at[3] = {x, y, z};
        std::memcpy(t.tip, at, sizeof at), std::memcpy(t.from, at, sizeof at);
        return t;
    };
    // a laser at the bar from a hand half a metre off it, and from one right at it
    auto ray = [&](float z, bool pressed) {
        input::Pointer p;
        p.id = 3, p.pressed = pressed;
        p.origin[0] = bar[0], p.origin[1] = bar[1], p.origin[2] = z;
        return p;
    };
    in.Tick({ray(bar[2] + 0.5f, false)}, {palm(bar[0], bar[1], bar[2] + 0.5f)}, 0.02);
    CHECK(in.Describe().find("bar") != std::string::npos);
    in.Tick({ray(bar[2] + 0.05f, true)}, {palm(bar[0], bar[1], bar[2] + 0.05f)}, 0.02);
    CHECK(in.Describe().find("none") != std::string::npos);
    // ...and it doesn't press as the hand pulls back with it still down
    in.Tick({ray(bar[2] + 0.5f, true)}, {palm(bar[0], bar[1], bar[2] + 0.5f)}, 0.02);
    in.Tick({ray(bar[2] + 0.5f, true)}, {palm(bar[0] + 0.1f, bar[1], bar[2] + 0.5f)}, 0.02);
    CHECK(Near(w.Scenes().at(0).pose.m[3], 0));
    // a press held keeps going when the hand gets there, and pulls the scene in: half as far from
    // the eye, well under half as far along the ray
    in.Tick({ray(bar[2] + 0.5f, false)}, {}, 0.02);
    input::Pointer p = ray(-0.4f, false);
    p.origin[1] = 1.5f;
    const float d[3] = {0, bar[1] - 1.5f, bar[2] + 0.4f};
    std::memcpy(p.dir, d, sizeof d);
    in.Tick({p}, {}, 0.02);
    p.pressed = true;
    in.Tick({p}, {}, 0.02);
    const float before = w.Scenes().at(0).pose.m[11];
    p.origin[2] = -0.3f;
    in.Tick({p}, {}, 0.02);
    const float after = w.Scenes().at(0).pose.m[11];
    CHECK(after > before + 0.105f);   // the hand came 10 cm nearer, and the scene more than that
    p.pressed = false;
    in.Tick({p}, {}, 0.02);

    // a pinch on the bar carries it with the hand, turning it to the eye
    const world::Placed now = w.Scenes().at(0);
    math34::Apply(now.pose, c, bar);
    touch::Pinch g;
    g.hand = 10, g.down = true;
    std::memcpy(g.at, bar, sizeof bar);
    in.Tick({}, {}, 0.02, {});
    in.Tick({}, {}, 0.02, {g});
    g.at[0] += 0.3f;
    in.Tick({}, {}, 0.02, {g});
    g.down = false;
    in.Tick({}, {}, 0.02, {g});
    const world::Placed moved = w.Scenes().at(0);
    float to[3];
    math34::Apply(moved.pose, c, to);
    CHECK(Near(to[0], bar[0] + 0.3f, 0.01f) && Near(to[1], bar[1], 0.01f) && Near(to[2], bar[2], 0.01f));
    CHECK(moved.pose.m[2] < -0.2f);   // its front turned toward the eye, to its left
    in.Free();
    w.Clear();
}

int main() {
    TestEveryFinger();
    TestPokes();
    TestHandsGo();
    TestPalm();
    TestRises();
    TestPinch();
    TestNear();
    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
