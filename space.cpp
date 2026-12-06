// The shared space, live (space.h).
#include "space.h"

#include "rendernode.h"
#include "../avatar/view/wearer.h"
#include "apps.h"
#include "backend.h"
#include "commands.h"
#include "handcut.h"
#include "modelscene.h"
#include "volume.h"

#include <signal.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <map>
#include <thread>

namespace space {

using avatar::Vec;

namespace {

constexpr int64_t kDrawNs = 22'000'000;   // a picture at most at half the displays' rate: the headset has games to run

volatile sig_atomic_t g_stop = 0;
void Stop(int) { g_stop = 1; }

int64_t MonoNs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1'000'000'000 + ts.tv_nsec;
}

double CpuSeconds() {
    rusage r;
    getrusage(RUSAGE_SELF, &r);
    return double(r.ru_utime.tv_sec + r.ru_stime.tv_sec) + double(r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6;
}

// The head now, for placing new scenes in front of it.
struct Looking {
    Vec between{0, 1.6, 0}, ahead{0, 0, -1};
};

// A new app scene: in front of the viewer, level, its front (+z) toward them. A window at eye
// height, a volume a little below it.
math34::M PlaceAhead(void *ctx, uint32_t kind, const float size[3]) {
    const Looking &l = *static_cast<const Looking *>(ctx);
    Vec level{l.ahead.x, 0, l.ahead.z};
    level = level.norm() > 1e-3 ? level.unit() : Vec{0, 0, -1};
    const double away = kind == FT_WINDOW ? 1.1 : 1.0 + size[2] / 2;
    const Vec at = Vec{l.between.x, l.between.y - (kind == FT_WINDOW ? 0.1 : 0.25), l.between.z} + level * away;
    const double yaw = volume::Facing(at, l.between) + volume::kPi;
    return math34::YawAt(yaw, 1, at.x, at.y, at.z);
}

// The admin commands' scenes (README.md): model files, owned by ft-space's own app.
class Admin {
public:
    Admin(world::World &w) : world_(w), app_(w.Join()) {}

    std::string Do(const spacecmd::Command &c, const Looking &l) {
        switch (c.kind) {
            case spacecmd::Command::kBad: return "error " + c.why + " (" + spacecmd::kUsage + ")";
            case spacecmd::Command::kQuit: return g_stop = 1, "ok";
            case spacecmd::Command::kList: return List();
            case spacecmd::Command::kAdd: return Add(c, l);
            default: break;
        }
        auto it = named_.find(c.name);
        if (it == named_.end()) return "error no volume called " + c.name;
        Shown &v = it->second;
        if (c.kind == spacecmd::Command::kRemove) {
            world_.Close(app_.id(), v.scene);
            named_.erase(it);
            return "ok";
        }
        volume::Place p = v.place;
        if (c.kind == spacecmd::Command::kFront) {
            p = volume::Ahead(l.between, l.ahead, v.floor, v.place.scale);
            p.yaw += v.turn;
        } else {
            p.at = c.at;
            if (c.hasYaw) p.yaw = c.yaw;
            if (c.hasScale) p.scale = c.scale;
            if (!volume::Valid(p))
                return "error move: out of reach (" + std::to_string(int(volume::kReach)) + " m each way) or a scale outside 0.05 to " + std::to_string(int(volume::kLargest));
        }
        v.place = p;
        world_.Move(app_.id(), v.scene, Pose(p));
        return "ok";
    }

    // The demo scene (--demo): three shapes on a table's height in front of the head. Made in an
    // app's scene space, so its front is +z, not a model file's -z.
    void Demo(const Looking &l) {
        std::string why;
        Shown v;
        v.scene = next_++, v.path = "(demo)";
        v.floor = l.between.y - 0.45, v.turn = volume::kPi;
        v.place = volume::Ahead(l.between, l.ahead, v.floor);
        v.place.yaw += v.turn;
        if (world_.Make(app_, v.scene, "Demo", modelscene::Demo().mesh, modelscene::Demo().mats, {}, why)) {
            world_.Move(app_.id(), v.scene, Pose(v.place));
            named_["demo"] = v;
        }
    }

    size_t count() const { return named_.size(); }

private:
    struct Shown {
        uint32_t scene = 0;
        std::string path;
        volume::Place place;
        double floor = 0;   // `front` stands it with its floor here...
        double turn = 0;    // ...turned this much more than a model file (whose front is -z)
    };

    static math34::M Pose(const volume::Place &p) { return math34::YawAt(p.yaw, p.scale, p.at.x, p.at.y, p.at.z); }

    std::string Add(const spacecmd::Command &c, const Looking &l) {
        if (named_.count(c.name)) return "error there is a volume called " + c.name + " already (remove it first)";
        if (int(named_.size()) >= volume::kMax) return "error " + std::to_string(volume::kMax) + " volumes at once at the most";
        bodyfile::Body body;
        std::string model, err;
        if (!volume::Load(c.path, body, model, err)) return "error " + err;
        const modelscene::Scene s = modelscene::FromBody(body);
        Shown v;
        v.scene = next_++, v.path = c.path;
        v.place = volume::Ahead(l.between, l.ahead, 0);
        if (!world_.Make(app_, v.scene, model.empty() ? "Volume" : model, s.mesh, s.mats, s.textures, err)) return "error " + err;
        world_.Move(app_.id(), v.scene, Pose(v.place));
        named_[c.name] = v;
        return "ok";
    }

    std::string List() const {
        std::string out = "ok " + std::to_string(named_.size());
        for (const auto &n : named_) {
            char line[200];
            const volume::Place &p = n.second.place;
            std::snprintf(line, sizeof line, "\n%s %.3f %.3f %.3f %.1f %.3f ", n.first.c_str(), p.at.x, p.at.y, p.at.z, p.yaw * 180 / volume::kPi, p.scale);
            out += line + n.second.path;
        }
        return out;
    }

    world::World &world_;
    world::App &app_;
    std::map<std::string, Shown> named_;
    uint32_t next_ = 1;
};

sheetplan::Pose PoseOf(const vr::HmdMatrix34_t &m) {
    sheetplan::Pose p;
    std::memcpy(p.m, m.m, sizeof p.m);
    return p;
}

}  // namespace

int Run(const Ask &ask) {
    signal(SIGINT, Stop);
    signal(SIGTERM, Stop);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    auto show = backend::Make(ask.backend);
    if (!show) return std::fprintf(stderr, "space: no backend called %s (sheet or projection)\n", ask.backend.c_str()), 2;
    const int sock = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    {
        sockaddr_un addr;
        const socklen_t len = ft_sock_addr(ask.own.c_str(), &addr);
        if (sock < 0 || !len || bind(sock, reinterpret_cast<sockaddr *>(&addr), len) != 0)
            return std::fprintf(stderr, "space: can't bind @%s (already running?)\n", ask.own.c_str()), 1;
    }
    vr::EVRInitError err = vr::VRInitError_None;
    vr::VR_Init(&err, vr::VRApplication_Overlay);
    if (err != vr::VRInitError_None) return close(sock), std::fprintf(stderr, "space: openvr: %s\n", vr::VR_GetVRInitErrorAsEnglishDescription(err)), 1;
    vroutput::Maker maker;
    EGLContext ctx = EGL_NO_CONTEXT;
    meshgpu::Renderer renderer;
    maker.who = "space", maker.egl = gpuctx::Load(), maker.modifiers = vroutput::Modifiers();
    maker.gbm = rendernode::Acquire("space");
    const int side = std::min(std::max(ask.side, 256), 2048);
    int status = maker.gbm && gpuctx::Open("space", maker.gbm, maker.egl, gpuctx::kDestroyImage, &maker.dpy, &ctx) && renderer.Init("space") &&
                         show->Make(maker, side)
                     ? 0
                     : 1;
    {
        world::World world(renderer);
        Looking looking;
        world.PlaceWith(PlaceAhead, &looking);
        Admin admin(world);
        apps::Listener listener(world);
        if (status == 0 && !listener.Open(ask.apps)) status = 1;
        if (status == 0) {
            std::printf("ft-space: the shared space, %dx%d an eye, %s; commands on @%s, apps on @%s\n", side, side, ask.backend.c_str(), ask.own.c_str(),
                        ask.apps.c_str());
        }
        backend::Head head;
        for (int e = 0; e < 2 && status == 0; ++e)
            vr::VRSystem()->GetProjectionRaw(vr::EVREye(e), &head.raw[e][0], &head.raw[e][1], &head.raw[e][2], &head.raw[e][3]);
        vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount];
        const int64_t start = MonoNs();
        int64_t lastStatus = start, drawnAt = 0;
        uint64_t drawnVersion = ~0ull;
        double drawnFor[3][4] = {};
        int draws = 0;
        double cpu0 = CpuSeconds();
        std::string line = "starting";
        bool demoDue = ask.demo;   // put up once the head is known

        while (status == 0 && !g_stop && (ask.seconds <= 0 || double(MonoNs() - start) / 1e9 < ask.seconds)) {
            const auto tick = std::chrono::steady_clock::now();
            const int64_t now = MonoNs();
            vr::VREvent_t ev;
            while (vr::VRSystem()->PollNextEvent(&ev, sizeof ev))
                if (ev.eventType == vr::VREvent_Quit) vr::VRSystem()->AcknowledgeQuit_Exiting(), g_stop = 1;

            vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding, 0, poses, vr::k_unMaxTrackedDeviceCount);
            const vr::TrackedDevicePose_t &hp = poses[vr::k_unTrackedDeviceIndex_Hmd];
            const bool valid = hp.bPoseIsValid;
            double pose[3][4] = {};
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 4; ++c) pose[r][c] = hp.mDeviceToAbsoluteTracking.m[r][c];
            if (valid) {
                double eyes[2][3];
                handcut::EyePositions(hp.mDeviceToAbsoluteTracking, eyes);
                looking.between = Vec{(eyes[0][0] + eyes[1][0]) / 2, (eyes[0][1] + eyes[1][1]) / 2, (eyes[0][2] + eyes[1][2]) / 2};
                looking.ahead = wearer::Watch::Ahead(hp.mDeviceToAbsoluteTracking);
                if (demoDue) admin.Demo(looking), demoDue = false;
            }

            char buf[1100];
            sockaddr_un from{};
            socklen_t fromLen = sizeof from;
            ssize_t n;
            while ((n = recvfrom(sock, buf, sizeof buf - 1, 0, reinterpret_cast<sockaddr *>(&from), &fromLen)) > 0) {
                buf[n] = 0;
                while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == ' ')) buf[--n] = 0;
                const spacecmd::Command c = spacecmd::Parse(buf);
                const std::string reply = c.kind == spacecmd::Command::kState ? "ok " + line : admin.Do(c, looking);
                if (fromLen > offsetof(sockaddr_un, sun_path)) sendto(sock, reply.data(), reply.size(), 0, reinterpret_cast<sockaddr *>(&from), fromLen);
                fromLen = sizeof from;
            }
            listener.Tick();

            show->Show(maker);
            if (valid && !show->drawing() && now - drawnAt >= kDrawNs && (world.version() != drawnVersion || volume::Moved(drawnFor, pose))) {
                head.pose = PoseOf(hp.mDeviceToAbsoluteTracking);
                for (int e = 0; e < 2; ++e) head.eyeToHead[e] = PoseOf(vr::VRSystem()->GetEyeToHeadTransform(vr::EVREye(e)));
                const std::vector<world::Draw> list = world.Draws();
                if (show->Draw(head, list, renderer, maker)) ++draws;
                std::memcpy(drawnFor, pose, sizeof drawnFor);
                drawnVersion = world.version(), drawnAt = now;
            }

            if (now - lastStatus >= int64_t((ask.status > 0 ? ask.status : 2) * 1e9)) {
                const double dt = double(now - lastStatus) / 1e9, cpu1 = CpuSeconds();
                char text[200];
                std::snprintf(text, sizeof text, "%zu apps, %zu scenes; %s; %.1f draws/s; CPU %.1f%%", listener.count(), world.Scenes().size(),
                              show->visible() ? "shown" : "hidden", draws / dt, 100 * (cpu1 - cpu0) / dt);
                line = text;
                if (ask.status > 0) std::printf("%s\n", text);
                draws = 0, lastStatus = now, cpu0 = cpu1;
            }
            // with nothing to show there is nothing to keep up with
            std::this_thread::sleep_until(tick + std::chrono::microseconds(world.Scenes().empty() && !listener.count() ? 100000 : 5555));
        }
        show->Free(maker);
    }
    renderer.Done();
    gpuctx::Close(maker.dpy, ctx);
    if (maker.gbm) rendernode::Release();
    vr::VR_Shutdown();
    close(sock);
    return status;
}

}  // namespace space
