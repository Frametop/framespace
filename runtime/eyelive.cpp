#include "eyelive.h"
#include "eyeconsent.h"

#include <cstring>
#include <ctime>

namespace gaze {
namespace {

double Now() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

Pair Read(vr::IVRSystem &system) {
    vr::HmdVector2_t ndc[2]{};
    if (!system.GetEyeTrackedFoveationCenter(ndc, ndc+1)) return {{},Pair::Missing};
    if (!ndc[0].v[0] && !ndc[0].v[1] && !ndc[1].v[0] && !ndc[1].v[1]) return {{},Pair::Zero};
    Pair pair;
    for (int e : {0,1}) {
        const auto eye = vr::EVREye(e);
        const auto p = system.GetProjectionMatrix(eye, sheetplan::kNear, sheetplan::kFar);
        const auto transform = system.GetEyeToHeadTransform(eye);
        sheetplan::Pose pose;
        std::memcpy(pose.m, transform.m, sizeof pose.m);
        pair.dir[e] = Unproject(p.m,ndc[e].v[0],ndc[e].v[1],pose);
    }
    return pair;
}

} // namespace

Eligibility Presence() {
    auto *system = vr::VRSystem();
    auto *apps = vr::VRApplications();
    auto *overlay = vr::VROverlay();
    if (!system || !apps || !overlay || apps->GetCurrentSceneProcessId() ||
        apps->GetSceneApplicationState() != vr::EVRSceneApplicationState_None || overlay->IsDashboardVisible()) return {};
    const auto level = system->GetTrackedDeviceActivityLevel(vr::k_unTrackedDeviceIndex_Hmd);
    return {true,level == vr::k_EDeviceActivityLevel_UserInteraction,false};
}

namespace {
Eligibility State() {
    const auto presence = Presence();
    if (!presence.worn) return presence;
    auto *settings = vr::VRSettings();
    vr::EVRSettingsError error{};
    return {true,true,settings && settings->GetBool("steamvr","allowEyeTracking",&error) && error == vr::VRSettingsError_None};
}

} // namespace

void Live::Event(const vr::VREvent_t &ev) {
    using S = Stats;
    switch (ev.eventType) {
        case vr::VREvent_TrackedDeviceUserInteractionEnded:
            if (ev.trackedDeviceIndex == vr::k_unTrackedDeviceIndex_Hmd) poll_.Event(control,S::Doff,State);
            break;
        case vr::VREvent_ChaperoneUniverseHasChanged: return poll_.Event(control,S::Universe,State);
        case vr::VREvent_SeatedZeroPoseReset: return poll_.Event(control,S::Seated,State);
        case vr::VREvent_StandingZeroPoseReset: return poll_.Event(control,S::Standing,State);
        case vr::VREvent_IpdChanged: return poll_.Event(control,S::Ipd,State);
        case vr::VREvent_SceneApplicationStateChanged: return poll_.Event(control,S::Scene,State);
        case vr::VREvent_DashboardActivated: return poll_.Event(control,S::Dashboard,State);
    }
}

void Live::Tick(const char *pause, const vr::TrackedDevicePose_t &hmd, uint64_t frame, const world::World &world, bool sampleNow) {
    if (!hmd.bDeviceIsConnected || !hmd.bPoseIsValid || hmd.eTrackingResult != vr::TrackingResult_Running_OK)
        return poll_.Interrupt(control,"inactive");
    if (version_ != world.version()) {
        version_ = world.version();
        std::vector<std::pair<uint64_t,uint32_t>> ids;
        for (const auto &s : world.Scenes()) ids.emplace_back(s.app,s.scene);
        if (ids != scenes_) control.Reset("scene changed");
        scenes_ = std::move(ids);
    }
    const auto &m = hmd.mDeviceToAbsoluteTracking.m;
    const auto head = Vec{-m[0][2],-m[1][2],-m[2][2]}.unit();
    const auto grant = !scenes_.empty() ? eyeconsent::Read() : eyeconsent::Grant::Off;
    poll_.Tick(control,!pause,frame,head,grant,State,[] { return Read(*vr::VRSystem()); },Now,pause,sampleNow);
}

} // namespace gaze
