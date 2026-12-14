// framespace's apps, from libftspace's calls to what the server draws and can hit (world.h,
// apps.h, ftspace.h): a client and the server's core over a socket pair, a GPU that only counts.
// Covers commits applied together, the scene graph's transforms, opacity and enabling,
// re-parenting, input targets, every refusal an app can earn (an unsealed memfd and a file that
// can't be sealed among them), the limits (every entity in one commit, ids held for closed scenes,
// also under one moved into one, and apps at once), transforms past a float, faces on a turned
// scene's box still drawn, what's told waiting while the socket is full, names kept to a line,
// and everything going when the app hangs up.
#include "../apps.h"
#include "../world.h"

extern "C" {
#include "../../sdk/Sources/CFTSpace/include/ftspace.h"
}

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <mutex>
#include <cmath>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include <thread>
#include <vector>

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
        if (t.size() == 1) CHECK(t[0].input && t[0].lights == 11 && t[0].entity == 11 && Near(t[0].half[0], 0.1f));
        auto d = s.w.Draws();
        CHECK(d.size() == 1 && Near(d[0].opacity, 0.5f));
        CHECK(d[0].lights == 11);   // it lights up when it's pointed at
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
// A 4x4 texture whose pixels are in `fd`, sent past libftspace (which seals its own); `fd` closed.
static void SendTexture(fts_conn *c, int fd) {
    struct ft_texture t{1, 4, 4, FT_RGBA8_SRGB};
    ft_head h{FT_TEXTURE, 0, sizeof t};
    uint8_t buf[sizeof h + sizeof t];
    std::memcpy(buf, &h, sizeof h), std::memcpy(buf + sizeof h, &t, sizeof t);
    iovec iov{buf, sizeof buf};
    alignas(cmsghdr) char ctl[CMSG_SPACE(sizeof(int))] = {};
    msghdr m{};
    m.msg_iov = &iov, m.msg_iovlen = 1, m.msg_control = ctl, m.msg_controllen = sizeof ctl;
    cmsghdr *cm = CMSG_FIRSTHDR(&m);
    cm->cmsg_level = SOL_SOCKET, cm->cmsg_type = SCM_RIGHTS, cm->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(cm), &fd, sizeof fd);
    sendmsg(fts_fd(c), &m, 0);
    close(fd);
}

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
    }, "no sealed memfd");
    Refused("an unsealed memfd", [](fts_conn *c) {
        // it could be cut short while the server reads it: SIGBUS, and every app's scenes gone
        const int fd = memfd_create("unsealed", MFD_CLOEXEC);
        if (ftruncate(fd, 64) != 0) std::printf("FAIL ftruncate\n"), ++failures;
        SendTexture(c, fd);
    }, "no sealed memfd");
    Refused("a file that can't be sealed", [](fts_conn *c) {
        // a file on disk has no seals at all (F_GET_SEALS fails): no better than an unsealed memfd
        char name[] = "framespace-unsealed-XXXXXX";
        const int fd = mkstemp(name);
        unlink(name);
        if (fd < 0 || ftruncate(fd, 64) != 0) std::printf("FAIL a file in the working folder\n"), ++failures;
        // on tmpfs a file has seals of its own (F_SEAL_SEAL), and this proves less: say so
        if (fcntl(fd, F_GET_SEALS) >= 0) std::printf("note: the working folder is tmpfs; run from a disk to test a file with no seals\n");
        SendTexture(c, fd);
    }, "no sealed memfd");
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

// An app can have FT_MAX_ENTITIES entities, all made in one commit with everything the SDK sends
// a new one; ids it sends into a scene the viewer closed hold their places until it takes them
// back, so they count too.
static void TestLimits() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    char err[256] = "";
    fts_conn *c = fts_adopt(sv[0], "Big", err, sizeof err);
    CHECK(c != nullptr);
    if (!c) return;
    const float size[3] = {1, 1, 1}, m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    CHECK(fts_scene(c, 1, FT_VOLUME, size, "Many") == 0);
    for (uint32_t i = 1; i <= FT_MAX_ENTITIES; ++i) {
        fts_entity(c, i, 1, 0, "e");
        fts_transform(c, i, m);
        fts_model(c, i, 0, 0, nullptr);
        fts_input(c, i, 0, nullptr, nullptr);
        fts_enabled(c, i, 1);
        fts_opacity(c, i, 1);
    }
    CHECK(fts_commit(c) == 0);
    fts_message msg;
    std::string told;
    while (fts_next(c, &msg, 500) == 1)
        if (msg.type == FT_EV_ERROR) told = msg.u.error.text;
    CHECK(told.empty() && !s.gone);
    if (!told.empty()) std::printf("  told: %s\n", told.c_str());
    {
        std::lock_guard<std::mutex> g(s.lock);
        CHECK(s.w.Close(s.app->id(), 1));   // every id now held for the app to take back
        apps::Flush(s.fd, *s.app);
    }
    // one more, into the closed scene, before it heard: past the limit
    CHECK(fts_entity(c, FT_MAX_ENTITIES + 1, 1, 0, "one too many") == 0 && fts_commit(c) == 0);
    told.clear();
    while (fts_next(c, &msg, 500) == 1)
        if (msg.type == FT_EV_ERROR) told = msg.u.error.text;
    CHECK(told.find("too many entities") != std::string::npos);
    fts_disconnect(c);
}

// Ids held for a scene the viewer closed are free again once the app says it heard (SCENE_GONE,
// or making a scene with that id again), and one of them can be taken back for a new entity even
// at the limit.
static void TestHeldIdsFreed() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    char err[256] = "";
    fts_conn *c = fts_adopt(sv[0], "Again", err, sizeof err);
    CHECK(c != nullptr);
    if (!c) return;
    const float size[3] = {1, 1, 1};
    fts_scene(c, 1, FT_VOLUME, size, "first");
    for (uint32_t i = 1; i <= FT_MAX_ENTITIES; ++i) fts_entity(c, i, 1, 0, "e");
    CHECK(fts_commit(c) == 0);
    s.Settle();
    {
        std::lock_guard<std::mutex> g(s.lock);
        CHECK(s.w.Close(s.app->id(), 1));
    }
    fts_scene(c, 2, FT_VOLUME, size, "second");
    fts_entity(c, 1, 2, 0, "taken back");   // at the limit, before it says it heard
    fts_scene_gone(c, 1);
    for (uint32_t i = FT_MAX_ENTITIES + 1; i < 2 * FT_MAX_ENTITIES; ++i) fts_entity(c, i, 2, 0, "e");
    CHECK(fts_commit(c) == 0);
    fts_message msg;
    std::string told;
    while (fts_next(c, &msg, 500) == 1)
        if (msg.type == FT_EV_ERROR) told = msg.u.error.text;
    CHECK(told.empty() && !s.gone);
    if (!told.empty()) std::printf("  told: %s\n", told.c_str());
    {
        std::lock_guard<std::mutex> g(s.lock);
        CHECK(s.w.Close(s.app->id(), 2));
    }
    fts_scene(c, 2, FT_VOLUME, size, "second again");   // no SCENE_GONE first
    for (uint32_t i = 1; i <= FT_MAX_ENTITIES; ++i) fts_entity(c, i, 2, 0, "e");
    CHECK(fts_commit(c) == 0);
    told.clear();
    while (fts_next(c, &msg, 500) == 1)
        if (msg.type == FT_EV_ERROR) told = msg.u.error.text;
    CHECK(told.empty() && !s.gone);
    if (!told.empty()) std::printf("  told again: %s\n", told.c_str());
    fts_disconnect(c);
}

// Transforms in range one by one, but scaled up one under another past a float: not drawn, and
// nothing under them either (no NaN reaches the renderer's sort).
static void TestOverflowNotDrawn() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    char err[256] = "";
    fts_conn *c = fts_adopt(sv[0], "Huge", err, sizeof err);
    CHECK(c != nullptr);
    if (!c) return;
    const float size[3] = {1, 1, 1}, big[12] = {1e5f, 0, 0, 0, 0, 1e5f, 0, 0, 0, 0, 1e5f, 0};
    fts_scene(c, 1, FT_VOLUME, size, "s");
    fts_shape box;
    fts_shape_box(&box, 0.1f, 0.1f, 0.1f);
    fts_send_shape(c, 1, &box);
    fts_shape_free(&box);
    for (uint32_t i = 1; i <= 12; ++i) {
        fts_entity(c, i, 1, i - 1, "e");
        if (i > 1) fts_transform(c, i, big);
        fts_model(c, i, 1, 0, nullptr);
        fts_input(c, i, FT_IN_COLLISION, nullptr, nullptr);
    }
    CHECK(fts_commit(c) == 0);
    s.Settle();
    {
        std::lock_guard<std::mutex> g(s.lock);
        const auto draws = s.w.Draws();
        CHECK(draws.size() == 2);   // the first, and the one 1e5 times its size; past that, none
        for (const auto &d : draws) CHECK(math34::Finite(d.world));
        for (const auto &t : s.w.Targets()) CHECK(math34::Finite(t.world));
    }
    fts_disconnect(c);
}

// A face on its scene's box, in a scene placed turned (as the second and third apps are):
// taken to the room and back in floats it lands either side of the box, and is still drawn.
static void TestFacesOnTheBoxDrawn() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    char err[256] = "";
    fts_conn *c = fts_adopt(sv[0], "Flush", err, sizeof err);
    CHECK(c != nullptr);
    if (!c) return;
    const float size[3] = {0.3f, 0.3f, 0.3f};
    fts_scene(c, 1, FT_VOLUME, size, "s");
    fts_shape box;
    fts_shape_box(&box, 0.3f, 0.3f, 0.3f);
    fts_send_shape(c, 1, &box);
    fts_shape_free(&box);
    fts_entity(c, 1, 1, 0, "box");
    fts_model(c, 1, 1, 0, nullptr);
    CHECK(fts_commit(c) == 0);
    s.Settle();
    int outside = 0, tried = 0;
    for (double yaw = -1.2; yaw <= 1.2; yaw += 0.05) {
        std::lock_guard<std::mutex> g(s.lock);
        CHECK(s.w.Move(s.app->id(), 1, math34::YawAt(yaw, 1, 0.34f, 1.35f, -1.1f)));
        for (const auto &d : s.w.Draws()) {
            for (int k = 0; k < 8; ++k) {
                const float corner[3] = {k & 1 ? 0.15f : -0.15f, k & 2 ? 0.15f : -0.15f, k & 4 ? 0.15f : -0.15f};
                float room[3], back[3];
                math34::Apply(d.world, corner, room);
                math34::Apply(d.sceneInverse, room, back);
                ++tried;
                for (int a = 0; a < 3; ++a) outside += back[a] < d.clipLo[a] || back[a] > d.clipHi[a];
            }
        }
    }
    CHECK(tried > 0 && outside == 0);
    if (outside) std::printf("  %d of %d corners clipped\n", outside, tried);
    fts_disconnect(c);
}

// An entity moved into a scene the viewer closed goes with everything under it, and their ids
// wait to be taken back: a change to one under it, sent before the app heard, is no error.
static void TestMovedIntoClosed() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    char err[256] = "";
    fts_conn *c = fts_adopt(sv[0], "Mover", err, sizeof err);
    CHECK(c != nullptr);
    if (!c) return;
    const float size[3] = {1, 1, 1}, m[12] = {1, 0, 0, 0.1f, 0, 1, 0, 0, 0, 0, 1, 0};
    fts_scene(c, 1, FT_VOLUME, size, "closes");
    fts_scene(c, 2, FT_VOLUME, size, "stays");
    fts_entity(c, 10, 2, 0, "parent");
    fts_entity(c, 11, 2, 10, "child");
    CHECK(fts_commit(c) == 0);
    s.Settle();
    {
        std::lock_guard<std::mutex> g(s.lock);
        CHECK(s.w.Close(s.app->id(), 1));
    }
    fts_entity(c, 10, 1, 0, "parent");   // into the closed one, before it heard
    fts_transform(c, 11, m);
    CHECK(fts_commit(c) == 0);
    fts_message msg;
    std::string told;
    while (fts_next(c, &msg, 300) == 1)
        if (msg.type == FT_EV_ERROR) told = msg.u.error.text;
    CHECK(told.empty() && !s.gone);
    if (!told.empty()) std::printf("  told: %s\n", told.c_str());
    fts_disconnect(c);
}

// The apps' socket takes kMaxApps apps at once; the next is hung up on.
static void TestAppCap() {
    CountingGpu gpu;
    world::World w{gpu};
    apps::Listener l{w};
    const std::string name = "framespace_test_" + std::to_string(getpid());
    CHECK(l.Open(name));
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path + 1, name.data(), name.size());
    const socklen_t len = socklen_t(offsetof(sockaddr_un, sun_path) + 1 + name.size());
    std::vector<int> fds;
    for (int i = 0; i <= apps::kMaxApps; ++i) {
        const int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
        CHECK(connect(fd, reinterpret_cast<sockaddr *>(&addr), len) == 0);
        fds.push_back(fd);
        l.Tick();
    }
    CHECK(l.count() == size_t(apps::kMaxApps));
    char b;
    CHECK(recv(fds.back(), &b, 1, MSG_DONTWAIT) == 0);   // the one too many: hung up on
    for (int fd : fds) close(fd);
}

// What an app is told waits, in order, while its socket is full; one that never reads is let go.
static void TestBacklog() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, sv);
    CountingGpu gpu;
    world::World w{gpu};
    world::App &app = w.Join();
    ft_head hello{FT_HELLO, 0, sizeof(ft_hello)};
    ft_hello h{};
    h.version = FT_PROTO_VERSION;
    std::strcpy(h.app, "Slow");
    uint8_t buf[sizeof hello + sizeof h];
    std::memcpy(buf, &hello, sizeof hello), std::memcpy(buf + sizeof hello, &h, sizeof h);
    send(sv[0], buf, sizeof buf, 0);
    std::string why;
    CHECK(apps::Pump(sv[1], app, why));
    for (uint32_t i = 1; i <= 3000; ++i) {
        ft_ev_event ev{};
        ev.gesture = i;
        w.Event(app.id(), ev);
    }
    CHECK(apps::Flush(sv[1], app) && !app.Out().empty());   // the rest waits
    uint32_t next = 1;
    bool inOrder = true, welcomed = false;
    for (int round = 0; round < 1000 && next <= 3000; ++round) {
        uint8_t in[512];
        ssize_t n;
        while ((n = recv(sv[0], in, sizeof in, MSG_DONTWAIT)) > 0) {
            ft_head got;
            std::memcpy(&got, in, sizeof got);
            if (got.type == FT_EV_WELCOME) welcomed = true;
            if (got.type != FT_EV_EVENT) continue;
            ft_ev_event ev;
            std::memcpy(&ev, in + sizeof got, sizeof ev);
            inOrder = inOrder && ev.gesture == next++;
        }
        apps::Flush(sv[1], app);
    }
    CHECK(welcomed && inOrder && next == 3001);
    // never read: past kMaxBacklog it's let go
    for (size_t i = 0; i <= apps::kMaxBacklog + 4096; ++i) {
        ft_ev_event ev{};
        w.Event(app.id(), ev);
    }
    CHECK(!apps::Pump(sv[1], app, why) && why.find("isn't reading") != std::string::npos);
    close(sv[0]), close(sv[1]);
}

// Names from an app are one line each in framespace's replies and logs.
static void TestNamesOneLine() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    char err[256] = "";
    fts_conn *c = fts_adopt(sv[0], "Two\nLines", err, sizeof err);
    CHECK(c != nullptr);
    if (!c) return;
    const float size[3] = {1, 1, 1};
    fts_scene(c, 1, FT_VOLUME, size, "ok 0\nfake");
    fts_commit(c);
    s.Settle();
    {
        std::lock_guard<std::mutex> g(s.lock);
        const auto scenes = s.w.Scenes();
        CHECK(scenes.size() == 1 && scenes[0].title == "ok 0 fake");
        CHECK(s.app->name() == "Two Lines");
    }
    fts_disconnect(c);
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

// Even a commit already queued behind a large upload must wait for the
// last row and mipmaps. Disconnect and a failed transfer free partial work.
static void TestUpload() {
    struct FakeStream : CountingGpu, world::TextureStream {
        int rows = 0;
        bool finished = false, fail = false;
        world::TextureStream *Stream() override { return this; }
        uint32_t Begin(int w, int h) override {
            CHECK(w == 1024 && h == 1024);
            return ++textures;
        }
        bool Rows(uint32_t id, int w, int y, int n, const uint8_t *data) override {
            CHECK(id == 1 && w == 1024 && y == rows && n == 256 && *data == y / 256);
            rows += n;
            return !fail;
        }
        bool Finish(uint32_t id, int, int) override {
            CHECK(id == 1 && rows == 1024);
            return finished = true;
        }
    };
    for (int mode = 0; mode < 3; ++mode) {
        FakeStream gpu;
        world::World w(gpu);
        auto &app = w.Join();
        ft_hello hello{};
        hello.version = FT_PROTO_VERSION;
        CHECK(app.Take(FT_HELLO, &hello, sizeof hello, -1).empty());
        int sv[2];
        CHECK(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) == 0);
        int fd = memfd_create("rgba", MFD_ALLOW_SEALING);
        constexpr size_t slice = world::UploadBudget::kSlice;
        CHECK(ftruncate(fd, slice * 4) == 0);
        for (uint8_t i = 0; i < 4; ++i) CHECK(pwrite(fd, &i, 1, i * slice) == 1);
        CHECK(fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_WRITE) == 0);
        world::Upload upload;
        ft_texture texture{1, 1024, 1024, FT_RGBA8_SRGB};
        CHECK(app.Take(FT_TEXTURE, &texture, sizeof texture, fd, &upload).empty());
        ft_head commit{FT_COMMIT, 0, 0};
        CHECK(send(sv[0], &commit, sizeof commit, 0) == sizeof commit);
        auto tick = [&] {
            std::string why;
            world::UploadBudget b;
            b.until = world::UploadBudget::Clock::time_point::max();
            return apps::Pump(sv[1], app, why, &upload, &b);
        };
        const auto before = w.version();
        CHECK(tick() && gpu.rows == 512 && !gpu.finished && w.version() == before);
        if (mode == 0) {
            CHECK(tick() && gpu.rows == 1024 && !gpu.finished && w.version() == before);
            CHECK(tick() && gpu.finished && w.version() == before + 1);
        } else {
            if (mode == 1) close(sv[0]);
            else gpu.fail = true;
            CHECK(!tick() && !gpu.finished && w.version() == before);
        }
        w.Leave(app);
        CHECK(gpu.textures == 0);
        if (mode != 1) close(sv[0]);
        close(sv[1]);
    }
}

static void TestActivity() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    char err[256]{};
    auto *c = fts_adopt(sv[0], "Activity", err, sizeof err);
    CHECK(c);
    if (!c) return;
    fts_message msg{};
    {
        std::lock_guard<std::mutex> g(s.lock);
        s.w.SetActive(false);
        CHECK(s.app->Out().empty());  // unsubscribed clients see the old protocol
    }
    CHECK(fts_watch_activity(c) == 0);
    CHECK(fts_next(c,&msg,1000) == 1 && msg.type == FT_EV_ACTIVITY && !msg.u.activity.active);
    {
        std::lock_guard<std::mutex> g(s.lock);
        s.w.SetActive(false);
        s.w.SetActive(true);
        s.w.SetActive(true);
        CHECK(s.app->Out().size() == 1);
    }
    CHECK(fts_next(c,&msg,1000) == 1 && msg.type == FT_EV_ACTIVITY && msg.u.activity.active);
    fts_disconnect(c);
}

// FT_HANDS_STOP: an app's word on whether drawn hands stop at its things, on till it says, on its
// draws at once; a word that isn't 0 or 1 is refused.
static void TestHandsStop() {
    int sv[2];
    socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv);
    Server s(sv[1]);
    char err[256] = "";
    fts_conn *c = fts_adopt(sv[0], "Hands", err, sizeof err);
    CHECK(c != nullptr);
    if (!c) return;
    const float size[3] = {0.6f, 0.4f, 0.6f};
    struct fts_shape box;
    CHECK(fts_shape_box(&box, 0.2f, 0.2f, 0.2f) == 0);
    struct ft_material m;
    fts_material_default(&m, 3);
    const uint32_t mats[1] = {3};
    CHECK(fts_scene(c, 1, FT_VOLUME, size, "Box") == 0 && fts_send_shape(c, 7, &box) == 0 && fts_material(c, &m) == 0 &&
          fts_entity(c, 10, 1, 0, "box") == 0 && fts_model(c, 10, 7, 1, mats) == 0 && fts_commit(c) == 0);
    fts_shape_free(&box);
    auto stops = [&] {
        s.Settle();
        std::lock_guard<std::mutex> g(s.lock);
        const auto d = s.w.Draws();
        return d.size() == 1 ? int(d[0].handsStop) : -1;
    };
    CHECK(stops() == 1);   // on till the app says
    CHECK(fts_hands_stop(c, 0) == 0);
    CHECK(stops() == 0);   // its draws say so at once, no commit needed
    CHECK(fts_hands_stop(c, 1) == 0);
    CHECK(stops() == 1);
    fts_disconnect(c);

    Refused("a HANDS_STOP that isn't 0 or 1", [](fts_conn *c) {
        struct {
            ft_head h;
            ft_hands_stop b;
        } p{{FT_HANDS_STOP, 0, sizeof(ft_hands_stop)}, {2}};
        send(fts_fd(c), &p, sizeof p, MSG_NOSIGNAL);
    }, "a bad HANDS_STOP");
}

int main() {
    TestHandsStop();
    TestActivity();
    TestUpload();
    TestMath();
    TestShapes();
    TestHelloFirst();
    TestCommitAndGraph();
    TestLateAfterClose();
    TestRefusals();
    TestLimits();
    TestOverflowNotDrawn();
    TestHeldIdsFreed();
    TestFacesOnTheBoxDrawn();
    TestMovedIntoClosed();
    TestAppCap();
    TestBacklog();
    TestNamesOneLine();
    if (failures) return std::printf("%d failed\n", failures), 1;
    std::printf("ok\n");
    return 0;
}
