// The viewer's head and hands as an app is told of them (tracking.h): only an app that asked, only
// while it has an immersive space, in that space's own coordinates, once for each time the hands
// were seen, and never more than it has read.
#include "../tracking.h"

#include <cmath>
#include <cstdio>
#include <cstring>

static int failures = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c), ++failures; \
    } while (0)

static bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

struct NoGpu : world::Gpu {
    uint32_t Mesh(const world::MeshData &) override { return 1; }
    uint32_t Texture(const world::TextureData &) override { return 1; }
    void FreeMesh(uint32_t) override {}
    void FreeTexture(uint32_t) override {}
};

// An app whose scene stands at (1, 0, 2), turned a quarter left: its -z is the room's -x, its +x the room's -z.
struct Rig {
    NoGpu gpu;
    world::World w{gpu};
    world::App *app = &w.Join();
    tracking::Tracking t;
    handcut::Mat head{};
    int64_t now = 1'000'000'000;

    Rig() {
        for (int i = 0; i < 3; ++i) head.m[i][i] = 1;
        head.m[1][3] = 1.6f;
        w.PlaceWith([](void *, uint32_t, const float *, const std::vector<world::Placed> &) { return math34::YawAt(M_PI / 2, 1, 1, 0, 2); }, nullptr);
        ft_hello h{FT_PROTO_VERSION, "Test"};
        Take(FT_HELLO, h);
        app->Out().clear();
    }
    template <class T>
    void Take(uint16_t type, const T &body) {
        CHECK(app->Take(type, &body, sizeof body, -1).empty());
    }
    void Scene(uint32_t kind) {
        ft_scene s{1, kind, {1, 1, 1}, "Scene"};
        Take(FT_SCENE, s);
        CHECK(app->Take(FT_COMMIT, nullptr, 0, -1).empty());
        app->Out().clear();
    }
    void Ask(uint32_t flags) { Take(FT_TRACK, ft_track{flags}); }
    // Once, `ms` on; what the app was told (the last of it).
    bool Tick(const std::vector<handcut::Hand> &hands, uint64_t sightings, ft_ev_tracked &out, int ms = 5, bool drawn = false) {
        now += int64_t(ms) * 1'000'000;
        t.Tick(w, &head, hands, sightings, now, drawn);
        bool told = false;
        for (const auto &msg : app->Out()) {
            ft_head h;
            std::memcpy(&h, msg.data(), sizeof h);
            if (h.type != FT_EV_TRACKED || h.size != sizeof out) continue;
            std::memcpy(&out, msg.data() + sizeof h, sizeof out), told = true;
        }
        app->Out().clear();
        return told;
    }
};

// A right hand at `x` in the room, its joints a centimetre apart along the room's -z, unturned.
static handcut::Hand Hand(float x) {
    handcut::Hand h{};
    h.right = true, h.fit = true, h.captureNs = 77;
    for (int j = 0; j < 21; ++j) {
        h.p[j][0] = x, h.p[j][1] = 1, h.p[j][2] = -0.01f * float(j);
        h.q[j][3] = 1, h.radius[j] = 0.01f;
    }
    h.v[2] = -1;
    return h;
}

int main() {
    ft_ev_tracked ev;
    {   // not until it asks, nor in a window
        Rig r;
        r.Scene(FT_IMMERSIVE);
        CHECK(!r.Tick({Hand(0)}, 1, ev));
        r.Ask(FT_TRACK_HANDS);
        CHECK(r.Tick({Hand(0)}, 2, ev));
        r.Ask(0);
        CHECK(!r.Tick({Hand(0)}, 3, ev, 100));
        Rig q;
        q.Scene(FT_VOLUME);
        q.Ask(FT_TRACK_HANDS | FT_TRACK_HEAD);
        CHECK(!q.Tick({Hand(0)}, 1, ev, 100));
    }
    {   // in its scene's own space, once a sighting
        Rig r;
        r.Scene(FT_IMMERSIVE);
        r.Ask(FT_TRACK_HANDS | FT_TRACK_HEAD);
        CHECK(r.Tick({Hand(0)}, 1, ev));
        CHECK(ev.scene == 1 && ev.flags == (FT_TRACK_HANDS | FT_TRACK_HEAD));
        CHECK(ev.hand[0].tracked == 0 && ev.hand[1].tracked == 1 && ev.hands_ns == 77);
        // the room's (0, 1, 0) is 1 m along -x from the scene and 2 m along -z: the scene's (0,0,-1) and (+x, 2)
        const ft_hand &h = ev.hand[1];
        CHECK(Near(h.joint[0].p[0], 2) && Near(h.joint[0].p[1], 1) && Near(h.joint[0].p[2], -1));
        CHECK(Near(h.joint[10].p[0], 2.1f) && Near(h.joint[10].p[2], -1));   // the room's -z is its +x
        CHECK(Near(h.velocity[0], 1) && Near(h.velocity[2], 0));
        // a joint turned as the room is turned a quarter right in the scene
        CHECK(Near(h.joint[5].q[1], -std::sqrt(0.5f)) && Near(h.joint[5].q[3], std::sqrt(0.5f)));
        CHECK(Near(ev.head[3], 2) && Near(ev.head[7], 1.6f) && Near(ev.head[11], -1));
        CHECK(!r.Tick({Hand(0)}, 1, ev));                    // not seen again, and the head too soon
        CHECK(r.Tick({Hand(0)}, 1, ev, 12) && ev.flags == FT_TRACK_HEAD);
        // lost: still where it was for a moment, then not
        CHECK(r.Tick({}, 1, ev) && (ev.flags & FT_TRACK_HANDS) && ev.hand[1].tracked && Near(ev.hand[1].joint[0].p[0], 2) && Near(ev.hand[1].velocity[0], 0));
        CHECK(r.Tick({}, 2, ev, 300) && ev.hand[1].tracked && ev.hands_ns == 77);
        CHECK(r.Tick({}, 2, ev, 100) && (ev.flags & FT_TRACK_HANDS) && !ev.hand[1].tracked);
        CHECK(r.Tick({Hand(0.5f)}, 3, ev) && ev.hand[1].tracked && Near(ev.hand[1].velocity[0], 1));
    }
    {   // how late the viewer sees their hands
        Rig r;
        r.Scene(FT_IMMERSIVE);
        r.Ask(FT_TRACK_HANDS);
        CHECK(r.Tick({Hand(0)}, 1, ev) && ev.hands_late_ns == 0);
        r.t.Late(36'000'000);
        CHECK(r.Tick({Hand(0)}, 2, ev) && ev.hands_late_ns == 36'000'000);
    }
    {   // drawn hands move on between sightings: told as they are each time the head is, as of then
        Rig r;
        r.Scene(FT_IMMERSIVE);
        r.Ask(FT_TRACK_HANDS);
        CHECK(r.Tick({Hand(0)}, 1, ev, 5, true) && ev.hands_ns == uint64_t(r.now));
        const float was = ev.hand[1].joint[0].p[2];
        CHECK(!r.Tick({Hand(0.01f)}, 1, ev, 5, true));       // too soon
        CHECK(r.Tick({Hand(0.02f)}, 1, ev, 12, true) && (ev.flags & FT_TRACK_HANDS) && Near(std::fabs(ev.hand[1].joint[0].p[2] - was), 0.02f) &&
              ev.hands_ns == uint64_t(r.now));
        // as the cameras saw them: not till they're seen again
        CHECK(!r.Tick({Hand(0.03f)}, 1, ev, 12));
        // and drawn ones with none to draw, nothing
        CHECK(r.Tick({}, 1, ev, 12, true) && (ev.flags & FT_TRACK_HANDS));   // (lost: once)
        Rig q;
        q.Scene(FT_IMMERSIVE);
        q.Ask(FT_TRACK_HANDS);
        CHECK(!q.Tick({}, 0, ev, 12, true));
    }
    {   // a hand with no skeleton isn't one
        Rig r;
        r.Scene(FT_IMMERSIVE);
        r.Ask(FT_TRACK_HANDS);
        handcut::Hand h = Hand(0);
        h.fit = false;
        CHECK(r.Tick({h}, 1, ev) && !ev.hand[1].tracked && !(ev.flags & FT_TRACK_HEAD));
    }
    {   // one that isn't reading has one waiting, not a queue of them
        Rig r;
        r.Scene(FT_IMMERSIVE);
        r.Ask(FT_TRACK_HANDS);
        for (uint64_t s = 1; s < 50; ++s) r.t.Tick(r.w, &r.head, {Hand(0)}, s, r.now += 16'000'000);
        CHECK(r.app->Out().size() == 1);
    }
    {   // flags nobody knows are refused
        Rig r;
        ft_track t{64};
        CHECK(!r.app->Take(FT_TRACK, &t, sizeof t, -1).empty());
    }
    std::printf(failures ? "%d failures\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
