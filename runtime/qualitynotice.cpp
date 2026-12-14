#include "qualitynotice.h"
#include "eyelive.h"
#include "session.h"

namespace quality {
namespace {
const char *Message(Notice n, bool gaze) {
    switch (n) {
        case Notice::Disabled: return "FrameSpace: Foveation off\nUsing standard rendering for this session.";
        case Notice::Head: return "FrameSpace: Eye tracking unavailable\nThe sharp area follows your head.";
        case Notice::Active: return gaze ? "FrameSpace: Eye tracking restored" : "FrameSpace: Foveation active";
        default: return "";
    }
}
} // namespace

void SteamNotices::Tick(double now, const Session &s, bool visible, bool large, bool tracking, int face) {
    if (now < next_ || (!Steer(s.requested) && s.requested != Mode::Focus)) return;
    next_ = now + .25;
    const bool ready = visible && gaze::Presence().worn;
    const auto change = notices_.Update(now, ready ? State(s,large,tracking) : Notice::Quiet);
    if (change != Notice::Quiet) return Post(Message(change, Steer(s.requested)), face);
    // Once per run of SteamVR's eye tracker, after steering has held a while.
    if (!hinted_ && Steer(s.requested) && calibration_.Ready(now, ready && s.mode == Mode::Focus && tracking)) {
        hinted_ = true;
        const auto run = eyehint::TrackerRun(), path = eyehint::Path();
        if (!eyehint::Due(run, path)) return;
        eyehint::Mark(run, path);
        Post("FrameSpace: Detail follows your eyes\nIf it misses where you look, recalibrate eye tracking in SteamVR.", face);
    }
}

void SteamNotices::Post(const char *text, int face) {
    auto *api = vr::VRNotifications();
    auto *overlays = vr::VROverlay();
    const auto key = session::OverlayKey() + (face == 1 ? ".spare" : "");
    vr::VROverlayHandle_t handle{};
    queued_ = false;
    if (!api || !overlays || overlays->FindOverlay(key.c_str(), &handle) != vr::VROverlayError_None) {
        std::fprintf(stderr,"space: SteamVR notifications unavailable. %s\n",text);
        return;
    }
    const auto err = api->CreateNotification(handle,0,vr::EVRNotificationType_Transient,text,
                                            vr::EVRNotificationStyle_Application,nullptr,&id_);
    queued_ = err == vr::VRNotificationError_OK;
    if (queued_) std::printf("space: SteamVR notification %u queued. %s\n",id_,text);
    else std::fprintf(stderr,"space: SteamVR notification error %d. %s\n",int(err),text);
}

void SteamNotices::Shown(uint32_t id) const {
    if (queued_ && id == id_) std::printf("space: SteamVR notification %u shown\n",id);
}
} // namespace quality
