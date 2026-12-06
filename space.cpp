// The shared space's volumes, live (space.h).
#include "space.h"

#include "../avatar/view/bodygpu.h"
#include "../avatar/view/sheet.h"
#include "../avatar/view/stage.h"
#include "../avatar/view/wearer.h"
#include "../avatar/view/windowview.h"
#include "commands.h"
#include "handcut.h"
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
#include <memory>
#include <thread>

namespace space {

using avatar::Vec;

namespace {

constexpr int64_t kDrawNs = 22'000'000;   // a volume is drawn at most at half the displays' rate: the headset has games to run
constexpr double kInSight = 80 * 3.14159265358979323846 / 180;   // ...and only while within this of where the head looks
constexpr int kOrder = 4;   // among the overlays: over a shared room's people (3), under the panels (5-21)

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

// A model file's body and its name. False with `err` for a file that can't be read or has no body.
bool Read(const std::string &path, bodyfile::Body &body, std::string &name, std::string &err) {
    modelfile::Model model;
    bool has = false;
    if (!bodyfile::ReadFile(path, model, body, has, err)) return false;
    if (!has) return err = path + " has hands and no body", false;
    name = model.info.name.empty() ? "Volume" : model.info.name;
    return true;
}

// One volume: its model on the GPU, the balls it is within at rest, where it stands, and the
// sheet it is shown on (in slot `slot`: SteamVR's key for it).
struct Volume {
    std::string name, path, model;
    int slot = 0;
    bodygpu::Avatar avatar;
    std::vector<billboard::Ball> rest;
    volume::Place place;
    sheet::Sheet sheet;
    bool changed = true;   // moved, or new: drawn again whatever the eyes did
    double drawnFor[3][4] = {};   // the head pose it was last drawn for
    int64_t drawnAt = 0;

    void Free(const vroutput::Maker &maker) {
        sheet.Free(maker);
        avatar.Free();
    }
};

class Space {
public:
    explicit Space(stage::Stage &stage, int side) : stage_(stage), side_(side) {}
    ~Space() {
        for (auto &v : volumes_) v->Free(stage_.maker);
    }

    // The answer to one command. `eyes` and `ahead`: the head now, if `head` (else a volume put in
    // front of you stands in front of the room's middle).
    std::string Do(const spacecmd::Command &c, bool head, const Vec &between, const Vec &ahead) {
        Volume *v = Find(c.name);
        switch (c.kind) {
            case spacecmd::Command::kBad: return "error " + c.why + " (" + spacecmd::kUsage + ")";
            case spacecmd::Command::kState: return "ok " + status;
            case spacecmd::Command::kQuit: return g_stop = 1, "ok";
            case spacecmd::Command::kList: return List();
            case spacecmd::Command::kAdd: return Add(c, head ? between : Vec{0, 1.6, 0}, head ? ahead : Vec{0, 0, -1});
            default: break;
        }
        if (!v) return "error no volume called " + c.name;
        if (c.kind == spacecmd::Command::kRemove) return Remove(v), "ok";
        volume::Place p = v->place;
        if (c.kind == spacecmd::Command::kFront) {
            p = volume::Ahead(head ? between : Vec{0, 1.6, 0}, head ? ahead : Vec{0, 0, -1}, 0, v->place.scale);
        } else {
            p.at = c.at;
            if (c.hasYaw) p.yaw = c.yaw;
            if (c.hasScale) p.scale = c.scale;
            if (!volume::Valid(p)) return "error move: out of reach (20 m each way) or a scale outside 0.05 to 10";
        }
        v->place = p, v->changed = true;
        return "ok";
    }

    // One tick: what the GPU finished goes up, and each volume in sight is drawn again if the head
    // or it moved. `pose` and `eye`: the head and its eyes now, if `head`.
    void Tick(bool head, const double pose[3][4], const Vec eye[2], const Vec &ahead, int64_t now) {
        const Vec between = (eye[0] + eye[1]) * 0.5;
        for (auto &vp : volumes_) {
            Volume &v = *vp;
            v.sheet.Show(stage_.maker);
            if (!head || v.sheet.drawing() || now - v.drawnAt < kDrawNs) continue;
            if (!v.changed && v.sheet.visible() && !volume::Moved(v.drawnFor, pose)) continue;   // still: the picture up is right
            volume::View view;
            if (!volume::Seen(v.rest, v.place, eye, view)) {
                v.sheet.Hide();
                continue;
            }
            if (v.sheet.visible() && !mirror::InSight(view.sheet.glass, between, ahead, kInSight)) continue;   // behind you: as it was
            float bones[bodyfile::kRoles][12];
            volume::Bones(v.place, bones);
            vroutput::Buffer &into = v.sheet.Next(&view.sheet.glass);
            windowview::Draw(stage_.painter, v.avatar, bones, view.clip, view.sees, billboard::Light(), side_, side_);
            vroutput::Fence(stage_.maker, into);
            std::memcpy(v.drawnFor, pose, sizeof v.drawnFor);
            v.drawnAt = now, v.changed = false;
            ++draws;
        }
    }

    int shown() const {
        int n = 0;
        for (const auto &v : volumes_) n += v->sheet.visible();
        return n;
    }
    size_t count() const { return volumes_.size(); }

    std::string status = "starting";
    int draws = 0;

private:
    Volume *Find(const std::string &name) {
        for (auto &v : volumes_)
            if (v->name == name) return v.get();
        return nullptr;
    }

    std::string Add(const spacecmd::Command &c, const Vec &between, const Vec &ahead) {
        if (Find(c.name)) return "error there is a volume called " + c.name + " already (remove it first)";
        if (int(volumes_.size()) >= volume::kMax) return "error " + std::to_string(volume::kMax) + " volumes at once at the most";
        bodyfile::Body body;
        std::string model, err;
        if (!Read(c.path, body, model, err)) return "error " + err;
        int slot = 0;
        while (std::any_of(volumes_.begin(), volumes_.end(), [slot](const auto &v) { return v->slot == slot; })) ++slot;
        auto v = std::make_unique<Volume>();
        v->name = c.name, v->path = c.path, v->model = model, v->slot = slot;
        const std::string key = "frametop.space." + std::to_string(slot);
        if (!v->sheet.Make(stage_.maker, key.c_str(), model.c_str(), kOrder, side_, side_)) return v->sheet.Free(stage_.maker), "error its overlay can't be made";
        v->avatar.Upload(stage_.painter, body);
        v->rest = billboard::Balls(body);
        v->place = volume::Ahead(between, ahead, 0);
        volumes_.push_back(std::move(v));
        return "ok";
    }

    void Remove(Volume *v) {
        v->Free(stage_.maker);
        volumes_.erase(std::find_if(volumes_.begin(), volumes_.end(), [v](const auto &p) { return p.get() == v; }));
    }

    std::string List() const {
        std::string out = "ok " + std::to_string(volumes_.size());
        for (const auto &v : volumes_) {
            char line[200];
            std::snprintf(line, sizeof line, "\n%s %.3f %.3f %.3f %.1f %.3f %s ", v->name.c_str(), v->place.at.x, v->place.at.y, v->place.at.z,
                          v->place.yaw * 180 / 3.14159265358979323846, v->place.scale, v->sheet.visible() ? "shown" : "hidden");
            out += line + v->path;
        }
        return out;
    }

    stage::Stage &stage_;
    int side_;
    std::vector<std::unique_ptr<Volume>> volumes_;
};

}  // namespace

int Run(const Ask &ask) {
    signal(SIGINT, Stop);
    signal(SIGTERM, Stop);
    setvbuf(stdout, nullptr, _IOLBF, 0);
    const int sock = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    {
        sockaddr_un addr;
        const socklen_t len = ft_sock_addr(ask.own.c_str(), &addr);
        if (sock < 0 || !len || bind(sock, reinterpret_cast<sockaddr *>(&addr), len) != 0)
            return std::fprintf(stderr, "space: can't bind @%s (already running?)\n", ask.own.c_str()), 1;
    }
    stage::Stage stage;
    int status = stage.Open("space") ? 0 : 1;
    const int side = std::min(std::max(ask.side, 256), 1280);
    if (status == 0) std::printf("ft-space: the shared space, %dx%d an eye for each volume, on @%s\n", side, side, ask.own.c_str());
    {
        Space space(stage, side);
        vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount];
        const int64_t start = MonoNs();
        int64_t lastStatus = start;
        double cpu0 = CpuSeconds();

        while (status == 0 && !g_stop && (ask.seconds <= 0 || double(MonoNs() - start) / 1e9 < ask.seconds)) {
            const auto tick = std::chrono::steady_clock::now();
            const int64_t now = MonoNs();
            vr::VREvent_t ev;
            while (vr::VRSystem()->PollNextEvent(&ev, sizeof ev))
                if (ev.eventType == vr::VREvent_Quit) vr::VRSystem()->AcknowledgeQuit_Exiting(), g_stop = 1;

            vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding, 0, poses, vr::k_unMaxTrackedDeviceCount);
            const vr::TrackedDevicePose_t &hp = poses[vr::k_unTrackedDeviceIndex_Hmd];
            const bool head = hp.bPoseIsValid;
            double eyes[2][3] = {}, pose[3][4] = {};
            if (head) handcut::EyePositions(hp.mDeviceToAbsoluteTracking, eyes);
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 4; ++c) pose[r][c] = hp.mDeviceToAbsoluteTracking.m[r][c];
            const Vec eye[2] = {{eyes[0][0], eyes[0][1], eyes[0][2]}, {eyes[1][0], eyes[1][1], eyes[1][2]}};
            const Vec ahead = head ? wearer::Watch::Ahead(hp.mDeviceToAbsoluteTracking) : Vec{0, 0, -1};

            char buf[1100];
            sockaddr_un from{};
            socklen_t fromLen = sizeof from;
            ssize_t n;
            while ((n = recvfrom(sock, buf, sizeof buf - 1, 0, reinterpret_cast<sockaddr *>(&from), &fromLen)) > 0) {
                buf[n] = 0;
                while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == ' ')) buf[--n] = 0;
                const std::string reply = space.Do(spacecmd::Parse(buf), head, (eye[0] + eye[1]) * 0.5, ahead);
                if (fromLen > offsetof(sockaddr_un, sun_path)) sendto(sock, reply.data(), reply.size(), 0, reinterpret_cast<sockaddr *>(&from), fromLen);
                fromLen = sizeof from;
            }

            space.Tick(head, pose, eye, ahead, now);

            if (now - lastStatus >= int64_t((ask.status > 0 ? ask.status : 2) * 1e9)) {
                const double dt = double(now - lastStatus) / 1e9, cpu1 = CpuSeconds();
                char line[200];
                std::snprintf(line, sizeof line, "%zu volumes, %d shown; %.1f draws/s; CPU %.1f%%", space.count(), space.shown(), space.draws / dt,
                              100 * (cpu1 - cpu0) / dt);
                space.status = line;
                if (ask.status > 0) std::printf("%s\n", line);
                space.draws = 0, lastStatus = now, cpu0 = cpu1;
            }
            // with nothing to show there is nothing to keep up with
            std::this_thread::sleep_until(tick + std::chrono::microseconds(space.count() ? 11111 : 100000));
        }
    }
    stage.Close();
    close(sock);
    return status;
}

}  // namespace space
