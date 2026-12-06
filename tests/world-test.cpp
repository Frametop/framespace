// ft-space's apps, from libftspace's calls to what the server draws and can hit (world.h,
// apps.h, ftspace.h): a client and the server's core over a socket pair, a GPU that only counts.
// Covers commits applied together, the scene graph's transforms, opacity and enabling,
// re-parenting, input targets, every refusal an app can earn, and everything going when the
// app hangs up.
#include "../apps.h"
#include "../world.h"

extern "C" {
#include "../sdk/Sources/CFTSpace/include/ftspace.h"
}

#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <mutex>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <thread>

static int failures = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c), ++failures; \
    } while (0)

struct CountingGpu : world::Gpu {
    int meshes = 0, textures = 0, next = 1;
    uint32_t Mesh(const world::MeshData &) override { return ++meshes, uint32_t(next++); }
    uint32_t Texture(const world::TextureData &) override { return ++textures, uint32_t(next++); }
    void FreeMesh(uint32_t) override { --meshes; }
    void FreeTexture(uint32_t) override { --textures; }
};

// A server core on one end of a socket pair, pumped on a thread of its own until stopped.
struct Server {
    CountingGpu gpu;
    world::World w{gpu};
    world::App *app = nullptr;
    int fd = -1;
    std::atomic<bool> stop{false}, gone{false};
    std::string why;
    std::thread t;
    std::mutex lock;

    explicit Server(int end) : fd(end) {
        app = &w.Join();
        t = std::thread([this] {
            while (!stop && !gone) {
                {
                    std::lock_guard<std::mutex> g(lock);
                    if (!apps::Pump(fd, *app, why)) gone = true;
                }
                usleep(500);
            }
        });
    }
    ~Server() {
        stop = true;
        t.join();
        close(fd);
    }
    // Waits until the server has taken everything sent (a commit's effects show in `version`).
    void Settle() { usleep(20000); }
};

static bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

static void TestCommitAndGraph() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    char err[256] = "";
    fts_conn *c = fts_adopt(sv[0], "Test App", err, sizeof err);
    CHECK(c != nullptr);
    if (!c) return std::printf("  %s\n", err), void();

    const float size[3] = {0.6f, 0.4f, 0.6f};
    CHECK(fts_scene(c, 1, FT_VOLUME, size, "Box") == 0);
    struct fts_shape box;
    CHECK(fts_shape_box(&box, 0.2f, 0.2f, 0.2f) == 0);
    CHECK(box.vertices == 24 && box.indices == 36);
    CHECK(fts_send_shape(c, 7, &box) == 0);
    fts_shape_free(&box);
    struct ft_material m;
    fts_material_default(&m, 3);
    m.base[0] = 0.2f;
    CHECK(fts_material(c, &m) == 0);
    CHECK(fts_entity(c, 10, 1, 0, "parent") == 0);
    CHECK(fts_entity(c, 11, 1, 10, "child") == 0);
    const float up[12] = {1, 0, 0, 0, 0, 1, 0, 0.1f, 0, 0, 1, 0};
    const float right2[12] = {2, 0, 0, 0.3f, 0, 2, 0, 0, 0, 0, 2, 0};   // twice the size, 0.3 to the right
    CHECK(fts_transform(c, 10, right2) == 0);
    CHECK(fts_transform(c, 11, up) == 0);
    const uint32_t mats[1] = {3};
    CHECK(fts_model(c, 11, 7, 1, mats) == 0);
    s.Settle();
    {
        std::lock_guard<std::mutex> g(s.lock);
        CHECK(s.w.Draws().empty());   // nothing until the commit
        CHECK(s.gpu.meshes == 1);     // ...but the mesh is on the GPU already
    }
    const uint64_t before = s.w.version();
    CHECK(fts_commit(c) == 0);
    s.Settle();
    {
        std::lock_guard<std::mutex> g(s.lock);
        CHECK(s.w.version() > before);
        auto d = s.w.Draws();
        CHECK(d.size() == 1);
        if (d.size() == 1) {
            // scene pose: the default placer, (0, 1.4, -1.2); then x2 at +0.3; then +0.1 up (x2: 0.2)
            CHECK(Near(d[0].world.m[3], 0.3f) && Near(d[0].world.m[7], 1.4f + 0.2f) && Near(d[0].world.m[11], -1.2f));
            CHECK(Near(d[0].world.m[0], 2));
            CHECK(d[0].mats.size() == 1 && Near(d[0].mats[0].m.base[0], 0.2f));
            CHECK(Near(d[0].hi[0], 0.1f) && Near(d[0].lo[1], -0.1f));
        }
        CHECK(s.w.Targets().empty());   // no collision asked for
    }
    // the placement came back
    fts_message msg;
    bool placed = false;
    while (fts_next(c, &msg, 50) == 1)
        if (msg.type == FT_EV_PLACED && msg.u.placed.scene == 1) placed = Near(msg.u.placed.pose[7], 1.4f) && Near(msg.u.placed.size[0], 0.6f);
    CHECK(placed);

    // input: the parent is the target, the child collides
    CHECK(fts_input(c, 10, FT_IN_TARGET, nullptr, nullptr) == 0);
    CHECK(fts_input(c, 11, FT_IN_COLLISION | FT_IN_HOVER, nullptr, nullptr) == 0);
    CHECK(fts_opacity(c, 10, 0.5f) == 0);
    CHECK(fts_commit(c) == 0);
    s.Settle();
    {
        std::lock_guard<std::mutex> g(s.lock);
        auto t = s.w.Targets();
        CHECK(t.size() == 1);
        if (t.size() == 1) CHECK(t[0].input && t[0].hover && t[0].entity == 11 && Near(t[0].half[0], 0.1f));
        auto d = s.w.Draws();
        CHECK(d.size() == 1 && Near(d[0].opacity, 0.5f));
        CHECK(!d[0].hover);
        s.w.Hover(s.app->id(), 11);
        CHECK(s.w.Draws()[0].hover);
        // a tap goes to the app
        ft_ev_event ev{};
        ev.scene = 1, ev.entity = 11, ev.kind = FT_TAP, ev.source = FT_SRC_GAZE_PINCH;
        s.w.Event(s.app->id(), ev);
        apps::Flush(s.fd, *s.app);
    }
    bool tapped = false;
    while (fts_next(c, &msg, 50) == 1)
        if (msg.type == FT_EV_EVENT) tapped = msg.u.event.entity == 11 && msg.u.event.kind == FT_TAP;
    CHECK(tapped);

    // disabled: neither drawn nor hit; enabled again: both
    CHECK(fts_enabled(c, 10, 0) == 0 && fts_commit(c) == 0);
    s.Settle();
    {
        std::lock_guard<std::mutex> g(s.lock);
        CHECK(s.w.Draws().empty() && s.w.Targets().empty());
    }
    CHECK(fts_enabled(c, 10, 1) == 0);
    // re-parented to the scene's root: the parent's transform no longer applies
    CHECK(fts_entity(c, 11, 1, 0, "child") == 0 && fts_commit(c) == 0);
    s.Settle();
    {
        std::lock_guard<std::mutex> g(s.lock);
        auto d = s.w.Draws();
        CHECK(d.size() == 1 && Near(d[0].world.m[0], 1) && Near(d[0].world.m[3], 0) && Near(d[0].world.m[7], 1.5f));
        CHECK(!s.w.Targets()[0].input);   // no longer under the input target
    }
    // an entity under itself is refused, and the app hung up on with a reason
    CHECK(fts_entity(c, 12, 1, 11, "grandchild") == 0);
    CHECK(fts_entity(c, 11, 1, 12, "loop") == 0);
    CHECK(fts_commit(c) == 0);
    bool told = false;
    while (fts_next(c, &msg, 200) == 1)
        if (msg.type == FT_EV_ERROR) told = std::strstr(msg.u.error.text, "under itself") != nullptr;
    CHECK(told);
    s.Settle();
    CHECK(s.gone);
    fts_disconnect(c);
}

// The viewer closes a scene while the app is still sending to it: what the app sends before it
// hears is late, not wrong, so it's ignored and the app isn't hung up on.
static void TestLateAfterClose() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    char err[256] = "";
    fts_conn *c = fts_adopt(sv[0], "Late", err, sizeof err);
    CHECK(c != nullptr);
    if (!c) return;
    const float size[3] = {0.5f, 0.5f, 0.5f};
    CHECK(fts_scene(c, 1, FT_VOLUME, size, "Closed") == 0);
    CHECK(fts_entity(c, 10, 1, 0, "root") == 0);
    CHECK(fts_entity(c, 11, 1, 10, "child") == 0);
    CHECK(fts_commit(c) == 0);
    s.Settle();
    {
        std::lock_guard<std::mutex> g(s.lock);
        CHECK(s.w.Close(s.app->id(), 1));
        apps::Flush(s.fd, *s.app);
    }
    // sent before the app heard: changes to its entities, a new one in it, and a new size
    const float m[12] = {1, 0, 0, 0.1f, 0, 1, 0, 0, 0, 0, 1, 0};
    CHECK(fts_transform(c, 11, m) == 0);
    CHECK(fts_opacity(c, 10, 0.5f) == 0);
    CHECK(fts_enabled(c, 11, 0) == 0);
    CHECK(fts_input(c, 10, FT_IN_TARGET, nullptr, nullptr) == 0);
    CHECK(fts_entity(c, 12, 1, 10, "new") == 0);
    CHECK(fts_transform(c, 12, m) == 0);
    CHECK(fts_scene_size(c, 1, size) == 0);
    CHECK(fts_commit(c) == 0);
    fts_message msg;
    bool closed = false, error = false;
    while (fts_next(c, &msg, 100) == 1) {
        if (msg.type == FT_EV_CLOSED && msg.u.closed.id == 1) closed = true;
        if (msg.type == FT_EV_ERROR) error = true, std::printf("  told: %s\n", msg.u.error.text);
    }
    CHECK(closed && !error);
    s.Settle();
    CHECK(!s.gone);
    // the app hears and takes its ids back; a fresh scene and the same ids work again
    CHECK(fts_scene_gone(c, 1) == 0);
    CHECK(fts_entity_gone(c, 10) == 0 && fts_entity_gone(c, 11) == 0 && fts_entity_gone(c, 12) == 0);
    CHECK(fts_commit(c) == 0);
    CHECK(fts_scene(c, 1, FT_VOLUME, size, "Again") == 0);
    CHECK(fts_entity(c, 10, 1, 0, "root") == 0);
    CHECK(fts_commit(c) == 0);
    s.Settle();
    CHECK(!s.gone);
    // ...and a change to an entity that never was is wrong again
    CHECK(fts_transform(c, 99, m) == 0 && fts_commit(c) == 0);
    bool told = false;
    while (fts_next(c, &msg, 200) == 1)
        if (msg.type == FT_EV_ERROR) told = std::strstr(msg.u.error.text, "no entity 99") != nullptr;
    CHECK(told);
    fts_disconnect(c);
}

// One refusal: what the app sent, and the words the reason has.
static void Refused(const char *what, void (*send)(fts_conn *), const char *words) {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    char err[256] = "";
    fts_conn *c = fts_adopt(sv[0], "Bad", err, sizeof err);
    CHECK(c != nullptr);
    if (!c) return;
    send(c);
    fts_message msg;
    std::string text;
    while (fts_next(c, &msg, 300) == 1)
        if (msg.type == FT_EV_ERROR) text = msg.u.error.text;
    if (text.find(words) == std::string::npos) std::printf("FAIL %s: told \"%s\", wanted \"%s\"\n", what, text.c_str(), words), ++failures;
    s.Settle();
    CHECK(s.gone);
    {
        std::lock_guard<std::mutex> g(s.lock);
        s.w.Leave(*s.app);
        CHECK(s.gpu.meshes == 0 && s.gpu.textures == 0);   // everything it had went with it
        s.app = &s.w.Join();
        s.gone = true;
    }
    fts_disconnect(c);
}

static void TestRefusals() {
    Refused("index past the vertices", [](fts_conn *c) {
        const float p[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
        const uint32_t ix[3] = {0, 1, 3};
        fts_mesh(c, 1, 3, p, nullptr, nullptr, 3, ix, 0, nullptr);
    }, "index past");
    Refused("a NaN position", [](fts_conn *c) {
        const float p[9] = {0, 0, 0, NAN, 0, 0, 0, 1, 0};
        const uint32_t ix[3] = {0, 1, 2};
        fts_mesh(c, 1, 3, p, nullptr, nullptr, 3, ix, 0, nullptr);
    }, "isn't a number");
    Refused("a part outside the indices", [](fts_conn *c) {
        const float p[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
        const uint32_t ix[3] = {0, 1, 2};
        const ft_part part = {0, 6, 0};
        fts_mesh(c, 1, 3, p, nullptr, nullptr, 3, ix, 1, &part);
    }, "part outside");
    Refused("a mesh id used twice", [](fts_conn *c) {
        fts_shape s;
        fts_shape_box(&s, 1, 1, 1);
        fts_send_shape(c, 5, &s), fts_send_shape(c, 5, &s);
        fts_shape_free(&s);
    }, "in use");
    Refused("a texture too big", [](fts_conn *c) {
        static uint8_t px[5000 * 4] = {};
        fts_texture(c, 1, 5000, 1, FT_RGBA8_SRGB, px);
    }, "out of range");
    Refused("a texture with no memfd", [](fts_conn *c) {
        struct ft_texture t{1, 4, 4, FT_RGBA8_SRGB};
        ft_head h{FT_TEXTURE, 0, sizeof t};
        uint8_t buf[sizeof h + sizeof t];
        std::memcpy(buf, &h, sizeof h), std::memcpy(buf + sizeof h, &t, sizeof t);
        send(fts_fd(c), buf, sizeof buf, 0);
    }, "no memfd");
    Refused("an entity in no scene", [](fts_conn *c) {
        fts_entity(c, 1, 9, 0, "x");
        fts_commit(c);
    }, "no scene");
    Refused("a transform of nothing", [](fts_conn *c) {
        const float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
        fts_transform(c, 4, m);
        fts_commit(c);
    }, "no entity");
    Refused("a NaN transform", [](fts_conn *c) {
        const float size[3] = {1, 1, 1};
        fts_scene(c, 1, FT_VOLUME, size, "s");
        fts_entity(c, 1, 1, 0, "x");
        const float m[12] = {1, 0, 0, NAN, 0, 1, 0, 0, 0, 0, 1, 0};
        fts_transform(c, 1, m);
        fts_commit(c);
    }, "isn't a number");
    Refused("too many scenes", [](fts_conn *c) {
        const float size[3] = {1, 1, 1};
        for (uint32_t i = 1; i <= FT_MAX_SCENES + 1; ++i) fts_scene(c, i, FT_VOLUME, size, "s");
        fts_commit(c);
    }, "too many scenes");
    Refused("entities too deep", [](fts_conn *c) {
        const float size[3] = {1, 1, 1};
        fts_scene(c, 1, FT_VOLUME, size, "s");
        for (uint32_t i = 1; i <= 200; ++i) fts_entity(c, i, 1, i - 1, "x");
        fts_commit(c);
    }, "deep");
    Refused("an unknown message", [](fts_conn *c) {
        ft_head h{999, 0, 0};
        send(fts_fd(c), &h, sizeof h, 0);
    }, "unknown message");
    Refused("a message the wrong size", [](fts_conn *c) {
        uint8_t buf[sizeof(ft_head) + 3] = {};
        ft_head h{FT_TRANSFORM, 0, 3};
        std::memcpy(buf, &h, sizeof h);
        send(fts_fd(c), buf, sizeof buf, 0);
    }, "wrong size");
}

static void TestHelloFirst() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    ft_head h{FT_COMMIT, 0, 0};
    send(sv[0], &h, sizeof h, 0);
    usleep(30000);
    CHECK(s.gone && s.why.find("HELLO") != std::string::npos);
    close(sv[0]);
}

static void TestShapes() {
    fts_shape s;
    CHECK(fts_shape_sphere(&s, 0.5f, 24) == 0);
    bool onSurface = true;
    for (uint32_t v = 0; v < s.vertices; ++v) onSurface = onSurface && Near(std::hypot(s.pos[v * 3], s.pos[v * 3 + 1], s.pos[v * 3 + 2]), 0.5f);
    CHECK(onSurface && s.indices % 3 == 0);
    // every triangle winds counter-clockwise seen from outside: its normal points away from the middle
    auto outward = [](const fts_shape &m) {
        int bad = 0;
        for (uint32_t t = 0; t < m.indices; t += 3) {
            const float *a = m.pos + 3 * m.idx[t], *b = m.pos + 3 * m.idx[t + 1], *c = m.pos + 3 * m.idx[t + 2];
            const float u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, w[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
            const float n[3] = {u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]};
            const float mid[3] = {(a[0] + b[0] + c[0]) / 3, (a[1] + b[1] + c[1]) / 3, (a[2] + b[2] + c[2]) / 3};
            const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (len < 1e-9f) continue;   // a cone's point
            if (n[0] * mid[0] + n[1] * mid[1] + n[2] * mid[2] <= 0) ++bad;
        }
        return bad;
    };
    CHECK(outward(s) == 0);
    fts_shape_free(&s);
    CHECK(fts_shape_box(&s, 1, 2, 3) == 0 && outward(s) == 0);
    fts_shape_free(&s);
    CHECK(fts_shape_cylinder(&s, 1, 0.3f, 16) == 0 && outward(s) == 0);
    fts_shape_free(&s);
    CHECK(fts_shape_cone(&s, 1, 0.3f, 16) == 0 && outward(s) == 0);
    fts_shape_free(&s);
}

static void TestMath() {
    math34::M a = math34::YawAt(0.7, 1.5, 1, 2, 3), inv;
    CHECK(math34::Inverse(a, inv));
    const math34::M id = math34::Mul(a, inv);
    const float want[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    bool ok = true;
    for (int i = 0; i < 12; ++i) ok = ok && Near(id.m[i], want[i]);
    CHECK(ok);
    math34::M zero;
    std::memset(zero.m, 0, sizeof zero.m);
    CHECK(!math34::Inverse(zero, inv));
}

int main() {
    TestMath();
    TestShapes();
    TestHelloFirst();
    TestCommitAndGraph();
    TestLateAfterClose();
    TestRefusals();
    if (failures) return std::printf("%d failed\n", failures), 1;
    std::printf("ok\n");
    return 0;
}
