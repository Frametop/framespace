// The shared space, live (space.h).
#include "space.h"

#include "rendernode.h"
#include "../avatar/view/wearer.h"
#include "apps.h"
#include "backend.h"
#include "backing.h"
#include "../screens/handtiming.h"
#include "admin.h"
#include "gputime.h"
#include "handsin.h"
#include "input.h"
#include "laser.h"
#include "panes.h"
#include "tracking.h"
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
#include <thread>

namespace space {

using avatar::Vec;

namespace {

constexpr double kSharper = 2;            // pixels drawn for each SteamVR would have an app draw: it goes easy on the displays, and the sheet is resampled
constexpr int64_t kDrawNs = 10'000'000;   // a picture at most for every one the displays show, while each is cheap...
constexpr int64_t kSlowNs = 22'000'000;   // ...or for every other: the headset has games to run
constexpr double kCheapMs = 2;            // of the GPU's, a picture
constexpr double kReadyS = 0.005;         // from drawing a picture to its being up
constexpr auto kTick = std::chrono::microseconds(5555), kPoll = std::chrono::microseconds(2000), kIdle = std::chrono::microseconds(100000);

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

sheetplan::Pose PoseOf(const vr::HmdMatrix34_t &m) {
    sheetplan::Pose p;
    std::memcpy(p.m, m.m, sizeof p.m);
    return p;
}

// What may be in front of a hand, for a head's eyes.
std::vector<world::Draw> Front(const front::Hands &hands, const std::vector<world::Draw> &draws, const backend::Head &head) {
    float eyes[2][3];
    for (int e = 0; e < 2; ++e) {
        const sheetplan::Pose at = sheetplan::EyePose(head, e);
        for (int k = 0; k < 3; ++k) eyes[e][k] = at.m[k][3];
    }
    return front::Before(hands.hands(), draws, eyes);
}

// Seconds from now till a picture drawn now is seen.
class Ahead {
public:
    double Seconds(int64_t now) {
        if (now - askedAt_ > 2'000'000'000) {
            askedAt_ = now;
            const float hz = vr::VRSystem()->GetFloatTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_DisplayFrequency_Float);
            const float photons = vr::VRSystem()->GetFloatTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_SecondsFromVsyncToPhotons_Float);
            if (hz >= 30 && hz <= 240) vsync_.hz = hz;
            if (photons >= 0 && photons < 0.05) vsync_.toPhotonsS = photons;
        }
        float since = 0;
        uint64_t frame = 0;
        if (!vr::VRSystem()->GetTimeSinceLastVsync(&since, &frame) || since < 0 || since > 0.1) return 0;
        vsync_.sinceS = since;
        return handtiming::Photons(vsync_, kReadyS);
    }

private:
    handtiming::Vsync vsync_;
    int64_t askedAt_ = INT64_MIN / 2;
};

}  // namespace

int Run(const Ask &ask) {
    signal(SIGINT, Stop);
    signal(SIGTERM, Stop);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    auto show = backend::Make(ask.backend);
    if (!show) return std::fprintf(stderr, "space: no backend called %s (sheet or projection)\n", ask.backend.c_str()), 2;
    meshgpu::Renderer renderer;
    world::World world(renderer);
    admin::Looking looking;
    world.PlaceWith(admin::PlaceAhead, &looking);
    input::Input in(world);
    admin::Admin own(world, in);
    if (!own.Open(ask.own)) return 1;
    vr::EVRInitError err = vr::VRInitError_None;
    vr::VR_Init(&err, vr::VRApplication_Overlay);
    if (err != vr::VRInitError_None) return std::fprintf(stderr, "space: openvr: %s\n", vr::VR_GetVRInitErrorAsEnglishDescription(err)), 1;
    vroutput::Maker maker;
    EGLContext ctx = EGL_NO_CONTEXT;
    maker.who = "space", maker.egl = gpuctx::Load(), maker.modifiers = vroutput::Modifiers();
    maker.gbm = rendernode::Acquire("space");
    const int side = std::min(std::max(ask.side, 256), 2048), order = std::min(std::max(ask.order, 0), 99);
    int status = maker.gbm && gpuctx::Open("space", maker.gbm, maker.egl, gpuctx::kDestroyImage, &maker.dpy, &ctx) && renderer.Init("space") &&
                         show->Make(maker, side, order)
                     ? 0
                     : 1;
    {
        apps::Listener listener(world);
        if (status == 0 && !listener.Open(ask.apps)) status = 1;
        if (status == 0) {
            std::printf("ft-space: the shared space, %dx%d an eye, %s; commands on @%s, apps on @%s\n", side, side, ask.backend.c_str(), ask.own.c_str(),
                        ask.apps.c_str());
        }
        backend::Head head;
        for (int e = 0; e < 2 && status == 0; ++e)
            vr::VRSystem()->GetProjectionRaw(vr::EVREye(e), &head.raw[e][0], &head.raw[e][1], &head.raw[e][2], &head.raw[e][3]);
        // as many pixels a tangent as SteamVR would have an app draw, and kSharper
        uint32_t wide = 0, tall = 0;
        if (status == 0) vr::VRSystem()->GetRecommendedRenderTargetSize(&wide, &tall);
        if (wide && head.raw[0][1] > head.raw[0][0]) head.sharp = kSharper * wide / (head.raw[0][1] - head.raw[0][0]);
        gputime::Timer gpu;
        if (status == 0) gpu.Open(), std::printf("SteamVR draws %ux%u an eye; sharp at %.0f pixels a tangent\n", wide, tall, head.sharp);
        vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount];
        const int64_t start = MonoNs();
        int64_t lastStatus = start, tickedAt = start, drawnAt = 0;
        uint64_t drawnVersion = ~0ull, drawnInput = ~0ull, drawnHands = 0;
        Ahead ahead;
        laser::Laser laser;
        handsin::HandsIn hands;
        tracking::Tracking tracking;
        panes::Panes panes;
        backing::Teller behind;
        std::string pressed;   // the last rays pressing, as logged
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
                if (demoDue) own.Demo(looking), demoDue = false;
            }

            own.Tick(looking, line);
            if (own.quit()) g_stop = 1;
            listener.Tick();

            // pointing: SteamVR's laser on the scenes' panes, the commands' rays, and the hands
            laser.Tick(panes.shown(), poses, looking.between, now);
            std::vector<input::Pointer> rays = laser.Pointers();
            for (const input::Pointer &p : own.Pointers()) rays.push_back(p);
            hands.Tick(valid ? &hp.mDeviceToAbsoluteTracking : nullptr, now);
            tracking.Tick(world, valid ? &hp.mDeviceToAbsoluteTracking : nullptr, hands.hands(), hands.sightings(), now);
            std::vector<input::Touch> touches = own.Touches();
            touches.insert(touches.end(), hands.touches().begin(), hands.touches().end());
            const float eye[3] = {float(looking.between.x), float(looking.between.y), float(looking.between.z)};
            if (valid) in.SetEye(eye);
            in.Tick(rays, touches, double(now - tickedAt) / 1e9, hands.pinches());
            tickedAt = now;
            // what each press was on, to tell a missed button from one that did nothing
            std::string presses = in.Pressed();
            if (presses != pressed && !presses.empty()) std::printf("pressed: %s\n", presses.c_str());
            pressed = std::move(presses);
            panes.Update(show->visible() ? paneplan::Plan(world.Scenes(), world.Targets(), looking.between) : std::vector<paneplan::Pane>(), now);

            listener.Flush();   // what this tick told the apps: a tick sooner than the next one's would

            show->Show(maker);
            gpu.Tick();
            const bool moved = world.version() != drawnVersion || in.version() != drawnInput || show->owes() || volume::Moved(drawnFor, pose);
            const bool handMoved = hands.front().version() != drawnHands;
            if (valid && !show->drawing() && now - drawnAt >= (gpu.usual() <= kCheapMs ? kDrawNs : kSlowNs) && (moved || handMoved)) {
                // for where the head will be when it's seen
                vr::TrackedDevicePose_t then;
                vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding, float(ahead.Seconds(now)), &then, 1);
                head.pose = PoseOf(then.bPoseIsValid ? then.mDeviceToAbsoluteTracking : hp.mDeviceToAbsoluteTracking);
                for (int e = 0; e < 2; ++e) head.eyeToHead[e] = PoseOf(vr::VRSystem()->GetEyeToHeadTransform(vr::EVREye(e)));
                std::vector<world::Draw> list = world.Draws();
                in.AddDraws(list);
                const std::vector<world::Draw> over = Front(hands.front(), list, head);
                drawnHands = hands.front().version();
                // (a hand with nothing in front of it, and nothing there before, changes nothing)
                if (moved || show->front() || !over.empty()) {
                    gpu.Begin();
                    if (show->Draw({head, list, over, hands.front().triangles(), double(now) / 1e9}, renderer, maker)) ++draws;
                    gpu.End();
                    std::memcpy(drawnFor, pose, sizeof drawnFor);
                    drawnVersion = world.version(), drawnInput = in.version(), drawnAt = now;
                }
            }

            // what's behind the hands, for ft-handview to draw them over
            if (valid && show->visible() && !hands.front().hands().empty() && behind.Due(now)) {
                head.pose = PoseOf(hp.mDeviceToAbsoluteTracking);
                for (int e = 0; e < 2; ++e) head.eyeToHead[e] = PoseOf(vr::VRSystem()->GetEyeToHeadTransform(vr::EVREye(e)));
                std::vector<world::Draw> list = world.Draws();
                in.AddDraws(list);
                behind.Tell(backing::Outlines(hands.front().hands(), list, head, [&](uint32_t mesh) { return renderer.Corners(mesh); }), now);
            }

            if (now - lastStatus >= int64_t((ask.status > 0 ? ask.status : 2) * 1e9)) {
                const double dt = double(now - lastStatus) / 1e9, cpu1 = CpuSeconds();
                char text[240];
                std::snprintf(text, sizeof text, "%zu apps, %zu scenes; %s, %dx%d an eye; %.1f draws/s; CPU %.1f%%, GPU %.1f ms a draw; stood %d times", listener.count(), world.Scenes().size(),
                              show->visible() ? "shown" : "hidden", show->size().w, show->size().h, draws / dt, 100 * (cpu1 - cpu0) / dt, gpu.Take(), show->stood());
                line = text;
                if (ask.status > 0) std::printf("%s\n", text);
                draws = 0, lastStatus = now, cpu0 = cpu1;
            }
            // with nothing to show there is nothing to keep up with; a picture goes up as soon as it's drawn
            const auto until = tick + (world.Scenes().empty() && !listener.count() ? kIdle : kTick);
            while (show->drawing() && std::chrono::steady_clock::now() + kPoll < until) std::this_thread::sleep_for(kPoll), show->Show(maker);
            std::this_thread::sleep_until(until);
        }
        panes.Free();
        show->Free(maker);
        in.Free();
        world.Clear();
    }
    renderer.Done();
    gpuctx::Close(maker.dpy, ctx);
    if (maker.gbm) rendernode::Release();
    vr::VR_Shutdown();
    return status;
}

}  // namespace space
