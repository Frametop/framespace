// The shared space, live (space.h).
#include "space.h"

#include "../lib/draw/rendernode.h"
#include "../lib/draw/wearer.h"
#include "apps.h"
#include "backend.h"
#include "../hands/frametop/handtiming.h"
#include "admin.h"
#include "gputime.h"
#include "eyelive.h"
#include "exclusive.h"
#include "latch.h"
#include "qualitynotice.h"
#include "handcontact.h"
#include "handsin.h"
#include "input.h"
#include "laser.h"
#include "pace.h"
#include "panes.h"
#include "skeletons.h"
#include "solids.h"
#include "trace.h"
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
constexpr double kTickS = 0.005555;
constexpr auto kPoll = std::chrono::microseconds(1000), kIdle = std::chrono::microseconds(100000);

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

// How old the hands ft-handview draws are when they're seen: the cameras' pictures of them are, and a
// model is drawn where the hand will be by then. Hands from SteamVR are another tracker's to draw.
int64_t HandsLate(const handsin::HandsIn &hands, bool cameraLook) {
    return hands.fromFeed() && cameraLook ? tracking::kCameraHandsNs : 0;
}
bool CameraLook() { return handcut::Setting("HANDS_VIEW_MODEL", "camera") == "camera"; }

// The displays' clock, as SteamVR tells it.
class Display {
public:
    void Look(pace::Pace &pace) {
        const int64_t now = MonoNs();
        if (now - askedAt_ > 2'000'000'000) {
            askedAt_ = now;
            const float hz = vr::VRSystem()->GetFloatTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_DisplayFrequency_Float);
            const float photons = vr::VRSystem()->GetFloatTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd, vr::Prop_SecondsFromVsyncToPhotons_Float);
            if (hz >= 30 && hz <= 240) vsync_.hz = hz;
            if (photons >= 0 && photons < 0.05) vsync_.toPhotonsS = photons;
        }
        float since = 0;
        uint64_t frame = 0;
        const bool known = vr::VRSystem()->GetTimeSinceLastVsync(&since, &frame) && since >= 0 && since <= 0.1;
        const double at = double(MonoNs()) / 1e9;
        vsync_.sinceS = known ? since : 0, count_ = known ? frame : 0, vsyncAt_ = at - vsync_.sinceS;
        pace.Now(at, vsync_, count_, known);
    }

    double hz() const { return vsync_.hz; }
    uint64_t frame() const { return count_; }
    void Write(trace::Trace &trace) const { trace.Vsync(vsyncAt_, count_, vsync_.toPhotonsS, vsync_.hz); }

private:
    handtiming::Vsync vsync_;
    double vsyncAt_ = 0;
    uint64_t count_ = 0;
    int64_t askedAt_ = INT64_MIN / 2;
};

}  // namespace

int Run(const Ask &ask) {
    signal(SIGINT, Stop);
    signal(SIGTERM, Stop);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    quality::Session trial(ask.quality, ask.backend == "sheet");
    std::unique_ptr<gaze::Live> eyes;
    if (quality::Eyes(trial.requested)) eyes = std::make_unique<gaze::Live>(quality::Steer(trial.requested));
    latch::Observer observer;
    auto show = backend::Make(ask.backend, trial, eyes ? &eyes->control : nullptr, ask.latchStats ? &observer : nullptr);
    if (!show) return std::fprintf(stderr, "space: no backend called %s (sheet or projection)\n", ask.backend.c_str()), 2;
    handsin::From handsFrom = handsin::From::Auto;
    if (!handsin::ParseFrom(ask.handsFrom, handsFrom)) return std::fprintf(stderr, "space: hands from auto, feed or steamvr, not %s\n", ask.handsFrom.c_str()), 2;
    meshgpu::Renderer renderer;
    solids::Shapes shapes(renderer, handsolids::Dir());
    world::World world(shapes);
    admin::Looking looking;
    world.PlaceWith(admin::PlaceAhead, &looking);
    input::Input in(world);
    admin::Admin own(world, in);
    if (!own.Open(ask.own)) return 1;
    vr::EVRInitError err = vr::VRInitError_None;
    vr::VR_Init(&err, vr::VRApplication_Overlay);
    if (err != vr::VRInitError_None) return std::fprintf(stderr, "space: openvr: %s\n", vr::VR_GetVRInitErrorAsEnglishDescription(err)), 1;
    if (ask.latchStats) observer.Start();
    vroutput::Maker maker;
    EGLContext ctx = EGL_NO_CONTEXT;
    maker.who = "space", maker.egl = gpuctx::Load(), maker.modifiers = vroutput::Modifiers();
    maker.gbm = rendernode::Acquire("space");
    gputime::Timer gpu;
    const int order = std::min(std::max(ask.order, 0), 99);
    int status = maker.gbm && gpuctx::Open("space", maker.gbm, maker.egl, gpuctx::kDestroyImage, &maker.dpy, &ctx) && renderer.Init("space", ask.backend == "sheet" ? ask.quality.textBias() : 0.f) ? 0 : 1;
    if (!status && !gpu.Open()) trial.Lower("GPU timing unavailable");
    if (!status && !show->Make(maker, trial.cap, order)) status = 1;
    {
        apps::Listener listener(world);
        if (status == 0 && !listener.Open(ask.apps)) status = 1;
        if (status == 0) {
            std::printf("framespace: the shared space, %dx%d an eye, %s; commands on @%s, apps on @%s\n", trial.cap, trial.cap, ask.backend.c_str(), ask.own.c_str(),
                        ask.apps.c_str());
        }
        backend::Head head;
        for (int e = 0; e < 2 && status == 0; ++e)
            vr::VRSystem()->GetProjectionRaw(vr::EVREye(e), &head.raw[e][0], &head.raw[e][1], &head.raw[e][2], &head.raw[e][3]);
        // as many pixels a tangent as SteamVR would have an app draw, and kSharper
        uint32_t wide = 0, tall = 0;
        if (status == 0) vr::VRSystem()->GetRecommendedRenderTargetSize(&wide, &tall);
        if (wide && head.raw[0][1] > head.raw[0][0]) head.sharp = kSharper * wide / (head.raw[0][1] - head.raw[0][0]);
        if (status == 0) std::printf("%s\n", trial.Status().c_str()), std::printf("SteamVR draws %ux%u an eye; sharp at %.0f pixels a tangent\n", wide, tall, head.sharp);
        vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount];
        const int64_t start = MonoNs();
        int64_t lastStatus = start, lastEyes = start, tickedAt = start;
        uint64_t drawnVersion = ~0ull, drawnInput = ~0ull;
        quality::SteamNotices notices;
        Display display;
        pace::Pace pace;
        double beganAt = 0;   // the last picture, seconds
        laser::Laser laser;
        grips::Reader grips;
        handsin::HandsIn hands(fh::RuntimeDir(), handsFrom);
        skeletons::Skeletons skeletons;
        if (status == 0 && handsFrom != handsin::From::Feed) skeletons.Open();
        tracking::Tracking tracking;
        bool cameraLook = CameraLook();
        tracking.Late(HandsLate(hands, cameraLook));
        panes::Panes panes;
        solids::Teller teller;
        int64_t hiddenNs = 0;   // when the space went out of sight (0: in view), for the mesh folder's hand-off
        constexpr int64_t kYieldNs = 2'000'000'000;
        trace::Trace trace;
        if (!eyes && status == 0 && !trace.Open(ask.trace)) std::fprintf(stderr, "space: can't write %s\n", ask.trace.c_str());
        int64_t listedAt = 0;   // what's drawn, in the trace
        std::string pressed;   // the last rays pressing, as logged
        double drawnFor[3][4] = {};
        int draws = 0;
        double cpu0 = CpuSeconds();
        std::string line = "starting";
        Exclusive exclusive;
        bool demoDue = ask.demo;   // put up once the head is known

        while (status == 0 && !g_stop && (ask.seconds <= 0 || double(MonoNs() - start) / 1e9 < ask.seconds)) {
            const auto tick = std::chrono::steady_clock::now();
            const int64_t now = MonoNs();
            vr::VREvent_t ev;
            while (vr::VRSystem()->PollNextEvent(&ev, sizeof ev)) {
                if (ev.eventType == vr::VREvent_SceneApplicationStateChanged) exclusive.Changed();
                if (eyes && !exclusive.paused()) eyes->Event(ev);
                if (ev.eventType == vr::VREvent_Notification_Shown) notices.Shown(ev.data.notification.notificationId);
                if (ev.eventType == vr::VREvent_Quit) vr::VRSystem()->AcknowledgeQuit_Exiting(), g_stop = 1;
            }

            if (exclusive.due(now)) {
                const bool was = exclusive.paused();
                const auto scene = ftscene::Classify();
                exclusive.Observe(now,scene,scene == ftscene::Kind::Link && ftscene::PcGame());
                if (exclusive.paused() != was) {
                    if (exclusive.paused()) {
                        show->Hide();
                        panes.Free();
                        laser = {};
                        grips.Stop();
                        skeletons.actions().Update(false, false);
                        hands.Tick(nullptr,now);
                        in.Suspend();
                        if (eyes) eyes->Suspend();
                        if (shapes.publishing()) teller.Tell(shapes.session(),{},{},now);
                        trial.deadline = 0;
                        trial.pass = "hidden";
                        trial.insetDensity = 0;
                        line = "paused for exclusive VR";
                    } else {
                        pace = {};
                        tickedAt = lastStatus = now;
                        cpu0 = CpuSeconds();
                        draws = 0;
                        gpu.Take();
                        drawnVersion = ~0ull;
                        line = "resuming after exclusive VR";
                    }
                    world.SetActive(!exclusive.paused());
                    listener.Flush();
                    std::printf("space: %s\n",line.c_str());
                }
            }
            if (exclusive.paused()) {
                // Preserve clients and accept launch handshakes. No pose,
                // eye, hand, controller, rendering or overlay updates.
                own.Tick(looking,line);
                listener.Tick();
                if (own.quit() || listener.Idle(now,ask.idle)) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
                continue;
            }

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
            if (listener.Idle(MonoNs(), ask.idle)) break;

            // pointing: SteamVR's laser on the scenes' panes, the commands' rays, and the hands
            bool grab = false;
            for (const auto &pane : panes.shown())
                if (pane.at.entity && world.DragPoses(pane.at.app, pane.at.scene)) { grab = true; break; }
            grab = grab && valid && !vr::VROverlay()->IsDashboardVisible();
            skeletons.actions().Update(valid && hands.wantsSteamVR(), grab);
            if (grab) grips.Tick(poses, now, skeletons.actions());
            else grips.Stop();
            laser.Tick(panes.shown(), poses, looking.between, now, grips);
            std::vector<input::Pointer> rays = laser.Pointers();
            for (const input::Pointer &p : own.Pointers()) rays.push_back(p);
            hands.Tick(valid ? &hp.mDeviceToAbsoluteTracking : nullptr, now, valid && hands.wantsSteamVR() ? skeletons.Read(poses, now) : nullptr);
            // model hands: as ft-handview draws them, so what's held stays in the hand seen (handsin.h)
            const bool drawnHands = hands.fromFeed() && !cameraLook;
            tracking.Tick(world, valid ? &hp.mDeviceToAbsoluteTracking : nullptr, drawnHands ? hands.drawn() : hands.hands(), hands.sightings(), now,
                          drawnHands);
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

            const auto put = [&] {
                const auto result = show->Show(maker);
                if (result == vroutput::Result::Failed) {
                    std::fprintf(stderr, "space: GPU fence or overlay submission failed. Relaunch with --quality baseline.\n");
                    status = 1;
                }
                if (result != vroutput::Result::Passed) return;
                const double at = double(MonoNs()) / 1e9;
                const bool late = trial.mode == quality::Mode::Focus && !trial.last.overlap &&
                                  trial.deadline > 0 && at > trial.deadline;
                trial.Presented(at);
                if (eyes) eyes->control.Presented(at, trial.incomingVisible && std::string_view(trial.pass) == "detail");
                pace.Up(at - beganAt, late, trial.last.id), trace.Up(at, show->face(), show->changing());
            };
            put();
            if (status) break;
            gpu.Tick(trial);
            display.Look(pace);
            if (ask.latchStats && !show->drawing()) {
                const auto hint = observer.TakeHint();
                if (hint && hint == trial.last.id && !show->changing() &&
                    show->visible() && trial.mode == quality::Mode::Focus) pace.Behind(hint, double(MonoNs()) / 1e9);
            }
            const auto size = show->size();
            const auto sceneCount = world.Scenes().size();
            const bool settled = valid && show->visible() && !show->changing() && sceneCount;
            const bool split = trial.Split(std::max(size.w,size.h));
            const double checkAt = double(MonoNs()) / 1e9;
            if (eyes) {
                eyes->control.Refresh(display.hz());
                const char *pause = !show->visible() ? "hidden" : !split ? "direct" : nullptr;
                eyes->Tick(pause,hp,display.frame(),world,
                           !show->drawing() && pace.Due(checkAt,1));
            }
            notices.Tick(double(now) / 1e9,trial,settled,split,eyes && eyes->control.tracking(),show->face());
            if (valid && trace.on()) {
                head.pose = PoseOf(hp.mDeviceToAbsoluteTracking);
                for (int e = 0; e < 2; ++e) head.eyeToHead[e] = PoseOf(vr::VRSystem()->GetEyeToHeadTransform(vr::EVREye(e)));
                trace.Head(double(now) / 1e9, head);
                display.Write(trace);
            }
            const bool screensChanged = valid && !show->drawing() && !show->changing() && show->ScreensChanged(double(now) / 1e9);
            if (screensChanged) drawnVersion = ~0ull;
            const bool refit = !show->changing() && trial.Due(double(now) / 1e9);
            const bool glance = eyes && show->visible() && eyes->control.Due() &&
                                (!eyes->control.tracking() || trial.Detail(show->changing()));
            const bool moved = refit || glance || world.version() != drawnVersion || in.version() != drawnInput || volume::Moved(drawnFor, pose);
            const bool due = pace.Due(checkAt,1);
            if (glance && due && show->drawing()) ++eyes->control.stats.deferred;
            if (valid && !show->drawing() && moved && due) {
                // for where the head will be when it's seen
                beganAt = double(MonoNs()) / 1e9;
                const double till = pace.Photons(beganAt);
                trial.deadline = pace.Deadline(beganAt);
                pace.Began(beganAt);
                vr::TrackedDevicePose_t then;
                vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding, float(till), &then, 1);
                head.pose = PoseOf(then.bPoseIsValid ? then.mDeviceToAbsoluteTracking : hp.mDeviceToAbsoluteTracking);
                for (int e = 0; e < 2; ++e) head.eyeToHead[e] = PoseOf(vr::VRSystem()->GetEyeToHeadTransform(vr::EVREye(e)));
                std::vector<world::Draw> list = world.Draws();
                in.AddDraws(list);
                if (show->Draw({head, list, beganAt, gpu, sceneCount}, renderer, maker)) {
                    if (glance && trial.last.overlap) ++eyes->control.stats.transition;
                    ++draws;
                    trace.Drawn(beganAt, beganAt + till, head, show->stood(), show->changing(), show->plan());
                }
                if (now - listedAt > 500'000'000) trace.Things(double(now) / 1e9, list), listedAt = now;
                std::memcpy(drawnFor, pose, sizeof drawnFor);
                drawnVersion = world.version(), drawnInput = in.version();
            }

            // what's round the hands, for ft-handview to hide them behind
            teller.See(valid && show->visible() ? hands.hands() : std::vector<handcut::Hand>(), now);
            // Out of sight a while, it lets the hand mesh folder go for a server in view to have
            // (another runtime's: each has its own), its things taken back from ft-handview first.
            hiddenNs = show->visible() ? 0 : hiddenNs ? hiddenNs : now;
            const bool yield = hiddenNs && now - hiddenNs >= kYieldNs;
            if (yield && shapes.publishing()) {
                teller.Tell(shapes.session(), {}, {}, now);
                shapes.Release();
                std::fprintf(stderr, "space: out of sight, hand mesh directory let go\n");
            }
            if (!yield && shapes.Own(now) && teller.Due(now)) {
                head.pose = PoseOf(hp.mDeviceToAbsoluteTracking);
                for (int e = 0; e < 2; ++e) head.eyeToHead[e] = PoseOf(vr::VRSystem()->GetEyeToHeadTransform(vr::EVREye(e)));
                std::vector<world::Draw> list;
                if (valid && show->visible()) list = world.Draws(), in.AddDraws(list);
                // The detail window stands nearer than the sheet, often at what's in the hand, and
                // SteamVR hides an overlay behind a nearer one's plane, see-through or not.
                std::vector<handfront::Plane> planes;
                if (const sheetplan::Plan *sheet = valid && show->visible() ? show->plan() : nullptr) {
                    planes.push_back(solids::PlaneOf(*sheet));
                    if (const sheetplan::Plan *detail = show->detail()) planes.push_back(solids::PlaneOf(*detail));
                }
                teller.Tell(shapes.session(), solids::Around(teller.hands(), list, head, shapes), planes, now);
                // model hands bend round what's there, as ft-handview draws them (camera hands can't)
                if (hands.fromFeed() && !cameraLook)
                    teller.Bend(shapes.session(), now,
                                handcontact::Solve(valid && show->visible() ? hands.drawn() : std::vector<handcut::Hand>(), teller.list(),
                                                   [&](uint32_t mesh) { return shapes.Held(mesh); }));
            }

            if (now - lastStatus >= int64_t((ask.status > 0 ? ask.status : 2) * 1e9)) {
                cameraLook = CameraLook();   // (the hands' look can be changed, and their tracker)
                tracking.Late(HandsLate(hands, cameraLook));
                const double dt = double(now - lastStatus) / 1e9, cpu1 = CpuSeconds();
                char text[400];
                std::snprintf(text, sizeof text, "%zu apps, %zu scenes; %s, %dx%d an eye; %.1f draws/s; CPU %.1f%%, GPU %.1f ms a draw; stood %d times, %.0f ms a picture at most; hands from %s%s; %zu things round the hands, %d joints bent", listener.count(), sceneCount,
                              show->visible() ? "shown" : "hidden", show->size().w, show->size().h, draws / dt, 100 * (cpu1 - cpu0) / dt, gpu.Take(), show->stood(), show->Longest(), hands.source(), hands.fromFeed() ? "" : (" (" + skeletons.Seen() + ")").c_str(), teller.told(), teller.bent());
                line = text;
                if (ask.backend == "sheet") line += "; " + trial.Status();
                const bool report = now-lastEyes >= 30'000'000'000;
                if (report) {
                    line += show->DetailStatus();
                    if (ask.latchStats) line += "; " + observer.Status() + ", applied " + std::to_string(pace.advances());
                    lastEyes = now;
                }
                if (eyes) {
                    line += "; " + eyes->control.Status(report);
                }
                if (ask.status > 0) std::printf("%s\n", line.c_str());
                draws = 0, lastStatus = now, cpu0 = cpu1;
            }
            // with nothing to show there is nothing to keep up with; a picture goes up as soon as it's drawn
            const double rest = std::max(0.0, pace.Sleep(double(MonoNs()) / 1e9, kTickS));
            auto until = !sceneCount && !listener.count() ? tick + kIdle : std::chrono::steady_clock::now() + std::chrono::nanoseconds(int64_t(rest * 1e9));
            if (listener.uploading()) until = std::min(until, std::chrono::steady_clock::now() + std::chrono::milliseconds(1));
            const auto poll = quality::Large(trial.mode) ? kPoll / 2 : kPoll;
            while (!status && show->drawing() && std::chrono::steady_clock::now() + poll < until) std::this_thread::sleep_for(poll), put();
            if (!status) std::this_thread::sleep_until(until);
            // Check the last fraction of the wait before doing app intake.
            if (!status && show->drawing()) put();
        }
        if (ask.latchStats) std::printf("%s\n",observer.Status().c_str());
        observer.Stop();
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
