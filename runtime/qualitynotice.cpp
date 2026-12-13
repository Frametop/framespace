#include "qualitynotice.h"
#include "eyelive.h"
#include "session.h"

namespace quality {
namespace {
const char *Message(Notice n, bool gaze) {
    switch (n) {
        case Notice::Budget: return "FrameSpace: Foveation paused\nUsing lower resolution for smoother motion. Will retry.";
        case Notice::Disabled: return "FrameSpace: Foveation off\nUsing standard rendering for this session.";
        case Notice::Direct: return "FrameSpace: Foveation idle\nThis view already fits at full detail.";
        case Notice::Head: return "FrameSpace: Eye tracking unavailable\nThe sharp area follows your head.";
        case Notice::Base: return "FrameSpace: Foveation paused\nThe detail region is temporarily unavailable.";
        case Notice::Active: return gaze ? "FrameSpace: Eye-tracked foveation active" : "FrameSpace: Foveation active";
        default: return "";
    }
}
} // namespace

void SteamNotices::Tick(double now, const Session &s, bool visible, bool large, bool tracking, int face) {
    if (now < next_ || (s.requested != Mode::Gaze && s.requested != Mode::Focus)) return;
    next_ = now + .25;
    const bool ready = visible && gaze::Presence().worn;
    const auto change = notices_.Update(now, ready ? State(s,large,tracking) : Notice::Quiet);
    if (change == Notice::Quiet) return;
    const char *text = Message(change, s.requested == Mode::Gaze);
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
