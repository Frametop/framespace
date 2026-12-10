// ft-space's pointing and touching (input.h, chrome.h, paneplan.h): an app over a socket pair
// with one input target, rays and fingertips given to Input, and what the app hears back.
// Covers the nearest hit, tap against drag, drag ends when let go and when the ray goes, a grab
// bar moving and turning its scene (and keeping its size), a close button closing only when let
// go over it, touches, what lights up, nothing hit outside its scene's bounds, the glass meshes
// following the windows, and where the panes SteamVR's laser lands on stand.
#include "../apps.h"
#include "../input.h"
#include "../paneplan.h"
#include "../world.h"

extern "C" {
#include "../sdk/Sources/CFTSpace/include/ftspace.h"
}

#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

static int failures = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c), ++failures; \
    } while (0)

static bool Near(float a, float b, float tol = 1e-3f) { return std::fabs(a - b) < tol; }

struct CountingGpu : world::Gpu {
    int meshes = 0, next = 1;
    uint32_t Mesh(const world::MeshData &) override { return ++meshes, uint32_t(next++); }
    uint32_t Texture(const world::TextureData &) override { return uint32_t(next++); }
    void FreeMesh(uint32_t) override { --meshes; }
    void FreeTexture(uint32_t) override {}
};

// An app with one volume (0.6 x 0.4 x 0.6, at the default place: (0, 1.4, -1.2), facing +z) and
// one 0.2 m box at its middle that takes input and lights up. Pumped by hand: no threads.
struct Rig {
    CountingGpu gpu;
    world::World w{gpu};
    input::Input in{w};
    world::App *app = nullptr;
    int fd = -1;
    fts_conn *c = nullptr;
    std::string why;

    Rig() {
        int sv[2];
        socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
        fd = sv[1];
        app = &w.Join();
        // the hello waits for the welcome: answered from a thread of its own, just for that
        std::atomic<bool> joined{false};
        std::thread welcome([&] {
            while (!joined) apps::Pump(fd, *app, why), usleep(500);
        });
        char err[256] = "";
        c = fts_adopt(sv[0], "Input Test", err, sizeof err);
        joined = true;
        welcome.join();
        if (!c) std::printf("FAIL no connection: %s\n", err), std::exit(1);
        const float size[3] = {0.6f, 0.4f, 0.6f};
        fts_scene(c, 1, FT_VOLUME, size, "Box");
        fts_shape box;
        fts_shape_box(&box, 0.2f, 0.2f, 0.2f);
        fts_send_shape(c, 7, &box);
        fts_shape_free(&box);
        ft_material m;
        fts_material_default(&m, 3);
        fts_material(c, &m);
        fts_entity(c, 10, 1, 0, "target");
        const uint32_t mats[1] = {3};
        fts_model(c, 10, 7, 1, mats);
        fts_input(c, 10, FT_IN_TARGET | FT_IN_COLLISION | FT_IN_HOVER, nullptr, nullptr);
        fts_commit(c);
        Pump();
        Heard();   // the placement
    }
    ~Rig() {
        in.Free();
        w.Clear();
        fts_disconnect(c);
        close(fd);
    }
    void Pump() {
        for (int i = 0; i < 20; ++i) {
            apps::Pump(fd, *app, why);
            usleep(1000);
        }
    }
    // Everything the app was sent since the last call.
    std::vector<fts_message> Heard() {
        apps::Flush(fd, *app);
        std::vector<fts_message> out;
        fts_message msg;
        while (fts_next(c, &msg, 20) == 1) out.push_back(msg);
        return out;
    }
    std::vector<ft_ev_event> Events() {
        std::vector<ft_ev_event> out;
        for (const fts_message &m : Heard())
            if (m.type == FT_EV_EVENT) out.push_back(m.u.event);
        return out;
    }
    void Ray(uint32_t id, float ox, float oy, float oz, float dx, float dy, float dz, bool pressed) {
        input::Pointer p;
        p.id = id, p.pressed = pressed;
        p.origin[0] = ox, p.origin[1] = oy, p.origin[2] = oz, p.dir[0] = dx, p.dir[1] = dy, p.dir[2] = dz;
        in.Tick({p}, {});
    }
    void Tip(uint32_t id, float x, float y, float z) {
        input::Touch t;
        t.id = id, t.tip[0] = x, t.tip[1] = y, t.tip[2] = z;
        in.Tick({}, {t});
    }
    void Nothing() { in.Tick({}, {}); }
};

static world::Target Box(float z, uint32_t entity) {
    world::Target t;
    t.world = math34::YawAt(0, 1, 0, 1.4, z);
    for (int k = 0; k < 3; ++k) t.centre[k] = 0, t.half[k] = 0.1f;
    t.app = 1, t.scene = 1, t.entity = entity, t.input = true;
    return t;
}

static void TestCast() {
    const float o[3] = {0, 1.4f, 0}, ahead[3] = {0, 0, -2};   // not unit: Cast makes it so
    input::Hit hit;
    // the nearer of two boxes, whichever comes first in the list
    CHECK(input::Cast({Box(-2, 1), Box(-1, 2)}, {}, o, ahead, hit));
    CHECK(hit.entity == 2 && Near(hit.t, 0.9f) && Near(hit.point[2], -0.9f));
    const float aside[3] = {1, 0, 0}, none[3] = {0, 0, 0};
    CHECK(!input::Cast({Box(-1, 1)}, {}, o, aside, hit));
    CHECK(!input::Cast({Box(-1, 1)}, {}, o, none, hit));
    // a scene's bar, in front of its content
    world::Placed s;
    s.app = 1, s.scene = 1, s.pose = math34::YawAt(0, 1, 0, 1.4, -1.2);
    s.lo[0] = -0.3f, s.lo[1] = -0.2f, s.lo[2] = -0.3f, s.hi[0] = 0.3f, s.hi[1] = 0.2f, s.hi[2] = 0.3f;
    const float barFrom[3] = {0, 1.4f - 0.24f, 0};
    CHECK(input::Cast({Box(-1.2f, 1)}, {s}, barFrom, ahead, hit));
    CHECK(hit.part == chrome::Part::Bar && hit.entity == 0 && hit.input);
    const float closeFrom[3] = {-0.14f, 1.4f - 0.24f, 0};
    CHECK(input::Cast({}, {s}, closeFrom, ahead, hit) && hit.part == chrome::Part::Close);
    // a window's glass stops a ray and takes nothing; what stands in front of it is hit first
    world::Placed win = s;
    win.kind = FT_WINDOW;
    CHECK(input::Cast({}, {win}, o, ahead, hit) && hit.part == chrome::Part::Glass && !hit.input && !hit.hover && Near(hit.t, 1.5f, 0.002f));
    CHECK(input::Cast({}, {s}, o, ahead, hit) == false);   // a volume has no glass
    CHECK(input::Cast({Box(-1.4f, 3)}, {win}, o, ahead, hit) && hit.entity == 3);
    float lo[3], hi[3];
    chrome::Reach(s, lo, hi);
    CHECK(lo[1] < -0.2f - 0.04f && Near(hi[1], 0.2f) && hi[2] >= 0.3f);
}

static void TestTap() {
    Rig r;
    r.Ray(1, 0, 1.4f, 0, 0, 0, -1, false);
    CHECK(r.w.Draws().size() == 1 && r.w.Draws()[0].hover);   // what it's on lights up
    CHECK(r.in.Describe() == "1 1 1 10 entity 0\n");
    r.Ray(1, 0, 1.4f, 0, 0, 0, -1, true);
    CHECK(r.Events().empty());   // nothing until let go
    r.Ray(1, 0, 1.4f, 0, 0, 0.02f, -1, false);   // a degree's wobble, 2 cm there, is still a tap
    auto ev = r.Events();
    CHECK(ev.size() == 1);
    if (ev.size() == 1) {
        CHECK(ev[0].kind == FT_TAP && ev[0].entity == 10 && ev[0].scene == 1 && ev[0].source == FT_SRC_CONTROLLER && ev[0].gesture > 0);
        CHECK(Near(ev[0].local[2], 0.1f) && Near(ev[0].point[2], 0.1f) && Near(ev[0].local[0], 0));   // the box's front face
    }
    r.Ray(1, 0, 1.4f, 0, 1, 0, 0, false);
    CHECK(!r.w.Draws()[0].hover);   // looked away: nothing lit
    CHECK(r.in.Describe() == "1 none 0\n");
    // a press on nothing, let go on the box: no tap
    r.Ray(1, 0, 1.4f, 0, 1, 0, 0, true);
    r.Ray(1, 0, 1.4f, 0, 0, 0, -1, true);
    r.Ray(1, 0, 1.4f, 0, 0, 0, -1, false);
    CHECK(r.Events().empty());
}

static void TestDrag() {
    Rig r;
    r.Ray(1, 0, 1.4f, 0, 0, 0, -1, true);
    // the ray swings 5 cm to the right at the box's distance
    const float dist = 1.1f;
    r.Ray(1, 0, 1.4f, 0, 0.05f / dist, 0, -1, true);
    r.Ray(1, 0, 1.4f, 0, 0.08f / dist, 0, -1, true);
    r.Ray(1, 0, 1.4f, 0, 0.08f / dist, 0, -1, false);
    auto ev = r.Events();
    CHECK(ev.size() == 4);
    if (ev.size() == 4) {
        CHECK(ev[0].kind == FT_DRAG_BEGIN && ev[1].kind == FT_DRAG_CHANGE && ev[2].kind == FT_DRAG_CHANGE && ev[3].kind == FT_DRAG_END);
        CHECK(ev[0].gesture == ev[3].gesture);
        CHECK(Near(ev[0].translation[0], 0) && Near(ev[0].point[0], 0));   // it begins where it was pressed
        CHECK(Near(ev[3].translation[0], 0.08f, 0.005f) && Near(ev[3].translation[1], 0, 0.001f));
        CHECK(Near(ev[2].point[0], 0.08f, 0.005f));
    }
    // the ray goes mid-drag: the drag ends where it was, and nothing is tapped
    r.Ray(2, 0, 1.4f, 0, 0, 0, -1, true);
    r.Ray(2, 0, 1.4f, 0, 0.05f / dist, 0, -1, true);
    r.Nothing();
    ev = r.Events();
    CHECK(ev.size() == 3 && ev.back().kind == FT_DRAG_END);
    // ...and a press whose ray goes before it moved taps nothing
    r.Ray(3, 0, 1.4f, 0, 0, 0, -1, true);
    r.Nothing();
    CHECK(r.Events().empty());
}

// A drag's `local` is in the entity as it stood at the press, all the way to its end: the SDK
// follows a 2D view's drag by it (Window.swift Drag.at), and the view's layer may be made again,
// or its scene moved, mid-drag.
static void TestDragLocalFromThePress() {
    Rig r;
    const float dist = 1.1f;
    r.Ray(1, 0, 1.4f, 0, 0, 0, -1, true);
    r.Ray(1, 0, 1.4f, 0, 0.05f / dist, 0, -1, true);
    auto s = r.w.Scenes();
    CHECK(s.size() == 1);
    if (s.size() != 1) return;
    math34::M moved = s[0].pose;
    moved.m[3] += 0.5f;   // half a metre to the right, mid-drag
    CHECK(r.w.Move(r.app->id(), 1, moved));
    r.Ray(1, 0, 1.4f, 0, 0.08f / dist, 0, -1, true);
    r.Ray(1, 0, 1.4f, 0, 0.08f / dist, 0, -1, false);
    auto ev = r.Events();
    CHECK(ev.size() == 4);
    if (ev.size() != 4) return;
    const float local = ev[2].local[0] - ev[0].local[0], along = ev[2].translation[0] - ev[0].translation[0];
    CHECK(Near(local, along, 0.002f) && Near(local, 0.08f, 0.005f));
    if (!Near(local, along, 0.002f)) std::printf("  local moved %.4f, the ray %.4f\n", local, along);
}

static void TestMove() {
    Rig r;
    const float y = 1.4f - 0.24f;   // the bar's height
    r.Ray(1, 0, y, 0, 0, 0, -1, false);
    CHECK(r.in.Describe() == "1 1 1 0 bar 0\n");
    const uint64_t lit = r.in.version();
    std::vector<world::Draw> chrome;
    r.in.AddDraws(chrome);
    CHECK(chrome.size() == 3 && (chrome[0].hover || chrome[1].hover) && Near(chrome[2].world.m[7], y));   // the bar and close button, the bar lit, and the dot where the ray is
    r.Ray(1, 0, y, 0, 0, 0, -1, true);
    r.Ray(1, 0.5f, y, 0, 0, 0, -1, true);   // straight across: the scene follows, still facing +z
    auto s = r.w.Scenes();
    CHECK(s.size() == 1 && Near(s[0].pose.m[3], 0.5f) && Near(s[0].pose.m[11], -1.2f) && Near(s[0].pose.m[10], 1));
    bool placed = false;
    for (const fts_message &m : r.Heard()) placed |= m.type == FT_EV_PLACED && Near(m.u.placed.pose[3], 0.5f);
    CHECK(placed);   // the app was told
    // from off to the right, the ray at an angle: the scene turns to face where the ray comes from
    r.Ray(1, 1.5f, y, 0, -1, 0, -1, true);
    s = r.w.Scenes();
    if (s.size() == 1) {
        const float fx = s[0].pose.m[2], fz = s[0].pose.m[10];   // its +z, in the room
        CHECK(Near(fx, 1 / std::sqrt(2.f), 0.01f) && Near(fz, 1 / std::sqrt(2.f), 0.01f));
    }
    input::Hit hit;
    const float o[3] = {1.5f, y, 0}, d[3] = {-1, 0, -1};
    CHECK(input::Cast(r.w.Targets(), r.w.Scenes(), o, d, hit) && hit.part == chrome::Part::Bar);   // still under the ray
    r.Ray(1, 1.5f, y, 0, -1, 0, -1, false);
    CHECK(r.Events().empty());   // moving taps nothing
    r.Ray(1, 1.5f, y, 0, 1, 0, 0, false);
    CHECK(r.in.version() != lit);
}

static void TestClose() {
    Rig r;
    const float y = 1.4f - 0.24f;
    // pressed on the close button, let go off it: still there
    r.Ray(1, -0.14f, y, 0, 0, 0, -1, true);
    r.Ray(1, -0.14f, y, 0, 1, 0, 0, false);
    CHECK(r.w.Scenes().size() == 1);
    // pressed on the bar, let go on the close button: still there
    r.Ray(1, 0, y, 0, 0, 0, -1, true);
    r.Ray(1, 0, y, 0, -0.14f, 0, -0.9f, false);
    CHECK(r.w.Scenes().size() == 1);
    r.Heard();
    // pressed and let go on it: closed, and the app told
    r.Ray(1, -0.14f, y, 0, 0, 0, -1, true);
    r.Ray(1, -0.14f, y, 0, 0, 0, -1, false);
    CHECK(r.w.Scenes().empty() && r.w.Draws().empty());
    bool closed = false;
    for (const fts_message &m : r.Heard()) closed |= m.type == FT_EV_CLOSED && m.u.closed.id == 1;
    CHECK(closed);
}

static void TestTouch() {
    Rig r;
    r.Tip(4, 0, 1.4f, -0.5f);   // well short
    CHECK(r.Events().empty());
    r.Tip(4, 0, 1.4f, -1.098f);   // in the front face
    r.Tip(4, 0, 1.4f, -1.0f);     // out again
    auto ev = r.Events();
    CHECK(ev.size() == 1 && ev[0].kind == FT_TAP && ev[0].source == FT_SRC_TOUCH && ev[0].entity == 10);
    // in, along the face, out: a drag
    r.Tip(4, 0, 1.4f, -1.098f);
    r.Tip(4, 0.03f, 1.4f, -1.098f);
    r.Tip(4, 0.03f, 1.4f, -1.0f);
    ev = r.Events();
    CHECK(ev.size() == 3 && ev[0].kind == FT_DRAG_BEGIN && ev[1].kind == FT_DRAG_CHANGE && ev[2].kind == FT_DRAG_END && Near(ev[2].translation[0], 0.03f, 0.002f));
    // in, then the hand goes: let go
    r.Tip(4, 0, 1.4f, -1.098f);
    r.Nothing();
    ev = r.Events();
    CHECK(ev.size() == 1 && ev[0].kind == FT_TAP);
    // a fingertip on the bar does nothing: touches are for apps' targets
    r.Tip(5, 0, 1.4f - 0.24f, -0.9f);
    r.Nothing();
    CHECK(r.Events().empty() && Near(r.w.Scenes()[0].pose.m[3], 0));
}

// What an app's entity has outside its scene's bounds takes nothing: not a press meant for its
// own bar, nor one meant for another scene. Here a second scene 1.8 m further off has a target
// 100 m across, round the eye.
static void TestClippedToScene() {
    Rig r;
    const float size[3] = {0.6f, 0.4f, 0.6f}, centre[3] = {0, 0, 0}, half[3] = {50, 50, 50};
    fts_scene(r.c, 2, FT_VOLUME, size, "Wall");
    fts_entity(r.c, 20, 2, 0, "wall");
    fts_input(r.c, 20, FT_IN_TARGET | FT_IN_COLLISION, centre, half);
    fts_commit(r.c);
    r.Pump();
    r.Heard();
    CHECK(r.w.Move(r.app->id(), 2, math34::YawAt(0, 1, 0, 1.4, -3)));
    input::Hit hit;
    const float o[3] = {0, 1.4f, 0}, ahead[3] = {0, 0, -1};
    CHECK(input::Cast(r.w.Targets(), r.w.Scenes(), o, ahead, hit) && hit.scene == 1 && hit.entity == 10 && Near(hit.t, 1.1f));
    const float bar[3] = {0, 1.4f - 0.24f, 0};
    CHECK(input::Cast(r.w.Targets(), r.w.Scenes(), bar, ahead, hit) && hit.scene == 1 && hit.part == chrome::Part::Bar);
    // past scene 1, the wall takes the ray where it enters its own scene
    const float above[3] = {0, 2.2f, 0}, down[3] = {0, -0.8f, -3};
    CHECK(input::Cast(r.w.Targets(), r.w.Scenes(), above, down, hit) && hit.scene == 2 && hit.entity == 20);
    // and a fingertip inside the wall but outside its scene touches nothing
    r.Tip(6, 0, 1.4f, -0.5f);
    r.Nothing();
    CHECK(r.Events().empty());
}

// A scene made bigger stays that size while its bar moves it.
static void TestMoveKeepsSize() {
    Rig r;
    CHECK(r.w.Move(r.app->id(), 1, math34::YawAt(0, 2, 0, 1.4, -1.2)));
    r.Heard();
    input::Hit hit;
    float y = 0;
    for (float t = 1.4f; t > 0.5f && !y; t -= 0.005f) {   // the bar, wherever twice the size put it
        const float o[3] = {0, t, 0}, d[3] = {0, 0, -1};
        if (input::Cast(r.w.Targets(), r.w.Scenes(), o, d, hit) && hit.part == chrome::Part::Bar) y = t;
    }
    CHECK(y != 0);
    r.Ray(1, 0, y, 0, 0, 0, -1, true);
    r.Ray(1, 0.3f, y, 0, 0, 0, -1, true);
    r.Ray(1, 0.3f, y, 0, 0, 0, -1, false);
    auto s = r.w.Scenes();
    CHECK(s.size() == 1 && Near(s[0].pose.m[3], 0.3f) && Near(std::hypot(s[0].pose.m[0], s[0].pose.m[4], s[0].pose.m[8]), 2));
}

// A window's glass is one mesh for its size: resized, the old size's goes; closed, its own goes.
static void TestGlassFollowsWindows() {
    Rig r;
    const float size[3] = {0.5f, 0.3f, 0};
    fts_scene(r.c, 3, FT_WINDOW, size, "Window");
    fts_commit(r.c);
    r.Pump();
    std::vector<world::Draw> chrome;
    r.in.AddDraws(chrome);
    const int meshes = r.gpu.meshes;
    for (int i = 1; i <= 20; ++i) {
        const float bigger[3] = {0.5f + 0.01f * float(i), 0.3f, 0};
        fts_scene_size(r.c, 3, bigger);
        fts_commit(r.c);
        r.Pump();
        chrome.clear();
        r.in.AddDraws(chrome);
    }
    CHECK(r.gpu.meshes == meshes);
    CHECK(r.w.Close(r.app->id(), 3));
    chrome.clear();
    r.in.AddDraws(chrome);
    CHECK(r.gpu.meshes == meshes - 1);
}

// Where the ray from `from` to `at` crosses a pane, metres from its middle.
static bool OnPane(const paneplan::Pane &p, const avatar::Vec &from, const avatar::Vec &at) {
    const avatar::Vec d = at - from;
    const double down = d.dot(p.out);
    if (std::fabs(down) < 1e-9) return false;
    const avatar::Vec q = from + d * ((p.centre - from).dot(p.out) / down) - p.centre;
    return std::fabs(q.dot(p.right)) <= p.w / 2 && std::fabs(q.dot(p.up)) <= p.h / 2;
}

static void TestPanes() {
    const avatar::Vec eye{0, 1.6, 0}, hand{0.25, 1.1, -0.2};
    // a window turned 30 degrees, at twice its size: on its glass, over its bar and close button
    world::Placed win;
    win.app = 1, win.scene = 1, win.kind = FT_WINDOW, win.pose = math34::YawAt(M_PI / 6, 2, 0, 1.4, -1.2);
    win.lo[0] = -0.3f, win.lo[1] = -0.2f, win.lo[2] = -0.2f, win.hi[0] = 0.3f, win.hi[1] = 0.2f, win.hi[2] = 0.2f;
    auto at = [&](float x, float y, float z) { return paneplan::Point(win.pose, x, y, z); };
    auto panes = paneplan::Plan({win}, {}, eye);
    CHECK(panes.size() == 1 && panes[0].window);
    if (panes.size() != 1) return;
    const paneplan::Pane glass = panes[0];
    CHECK(Near(float((at(0.1f, 0.1f, -0.2f) - glass.centre).dot(glass.out)), 0));   // in its plane
    CHECK(glass.out.cross(glass.right).dot(glass.up) > 0.999);
    for (chrome::Part part : {chrome::Part::Bar, chrome::Part::Close}) {
        float c[3], h[3];
        chrome::Box(win, part, c, h, true);
        CHECK(OnPane(glass, hand, at(c[0], c[1], c[2])) && OnPane(glass, hand, at(c[0] - h[0], c[1] - h[1], c[2])));
    }
    // its corners and middle, read back from where SteamVR's mouse would say they are
    const avatar::Vec low = paneplan::At(glass, 0, 0), high = paneplan::At(glass, glass.w, glass.h), mid = paneplan::At(glass, glass.w / 2, glass.h / 2);
    CHECK((high - low).dot(glass.right) > 1.2 && (high - low).dot(glass.up) > 0.8 && (mid - glass.centre).norm() < 1e-9);
    // a head moving leaves a window's pane where it is
    CHECK(!paneplan::Stale(glass, paneplan::Plan({win}, {}, avatar::Vec{0.5, 1.2, 0.3})[0]));
    // a volume's faces the viewer, and a hand's ray at any corner of it or its bar crosses it
    world::Placed vol;
    vol.app = 1, vol.scene = 2, vol.pose = math34::YawAt(0.3, 1, 0.6, 1.2, -1.4);
    for (int k = 0; k < 3; ++k) vol.lo[k] = -0.2f, vol.hi[k] = 0.2f;
    panes = paneplan::Plan({vol}, {}, eye);
    CHECK(panes.size() == 1 && !panes[0].window);
    if (panes.size() != 1) return;
    CHECK(panes[0].out.dot((eye - panes[0].centre).unit()) > 0.999);
    for (int c = 0; c < 8; ++c) CHECK(OnPane(panes[0], hand, paneplan::Point(vol.pose, c & 1 ? 0.2f : -0.2f, c & 2 ? 0.2f : -0.2f, c & 4 ? 0.2f : -0.2f)));
    // ...still while the head sways, not once it's walked round
    CHECK(!paneplan::Stale(panes[0], paneplan::Plan({vol}, {}, eye + avatar::Vec{0.05, 0.02, 0})[0]));
    CHECK(paneplan::Stale(panes[0], paneplan::Plan({vol}, {}, eye + avatar::Vec{0.6, 0, 0})[0]));
    // an eye inside it: none
    CHECK(paneplan::Plan({vol}, {}, paneplan::Point(vol.pose, 0, 0, 0)).empty());
    // an immersive space: one for each thing in it that takes input, and no more than the most
    world::Placed space;
    space.app = 1, space.scene = 3, space.kind = FT_IMMERSIVE;
    for (int k = 0; k < 3; ++k) space.lo[k] = -50, space.hi[k] = 50;
    std::vector<world::Target> things;
    for (uint32_t i = 0; i < 40; ++i) {
        things.push_back(Box(-2 - float(i), 100 + i));
        things.back().scene = 3, things.back().input = i != 1;
    }
    CHECK(paneplan::Plan({space}, {things[0], things[1]}, eye).size() == 1);
    panes = paneplan::Plan({space}, things, eye);
    CHECK(panes.size() == paneplan::kCount && panes[0].entity == 100 && !panes[0].For(panes[1]));
}

int main() {
    TestCast();
    TestTap();
    TestDrag();
    TestDragLocalFromThePress();
    TestMove();
    TestClose();
    TestTouch();
    TestClippedToScene();
    TestMoveKeepsSize();
    TestGlassFollowsWindows();
    TestPanes();
    if (failures) return std::printf("%d failed\n", failures), 1;
    std::printf("input-test: ok\n");
    return 0;
}
