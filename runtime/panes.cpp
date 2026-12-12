// The overlays SteamVR's laser lands on (panes.h).
#include "session.h"
#include "panes.h"

#include "../lib/sys/ftsock.h"
#include "../lib/steamvr/vrscene.h"

#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace panes {

namespace {

constexpr int64_t kSceneNs = 500'000'000;   // how often SteamVR is asked whether a game runs

// The 3D mouse's helper lists SteamVR's overlays only every 20 s: a new one is told it at once.
void Announce(vr::VROverlayHandle_t o) {
    char key[vr::k_unVROverlayMaxKeyLength];
    vr::EVROverlayError err = vr::VROverlayError_None;
    vr::VROverlay()->GetOverlayKey(o, key, sizeof key, &err);
    if (err != vr::VROverlayError_None) return;
    static const int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    const std::string msg = std::string("overlay ") + key;
    if (fd >= 0) (void)ft_sock_send(fd, FT_SOCK_POINTER_HELPER, msg.data(), msg.size(), MSG_DONTWAIT);   // not running: nothing to tell
}

void Interactive(vr::VROverlayHandle_t o, bool on) { vr::VROverlay()->SetOverlayFlag(o, vr::VROverlayFlags_MakeOverlaysInteractiveIfVisible, on); }

}  // namespace

bool Panes::Make(vr::VROverlayHandle_t &overlay) {
    if (!spare_.empty()) return overlay = spare_.back(), spare_.pop_back(), true;
    const std::string key = session::OverlayKey() + ".pane" + std::to_string(made_);
    if (vr::VROverlay()->CreateOverlay(key.c_str(), "Frametop space", &overlay) != vr::VROverlayError_None)
        return std::fprintf(stderr, "space: can't create the overlay %s\n", key.c_str()), false;
    ++made_;
    uint8_t clear[8 * 8 * 4] = {};
    vr::VROverlay()->SetOverlayRaw(overlay, clear, 8, 8, 4);
    vr::VROverlay()->SetOverlayInputMethod(overlay, vr::VROverlayInputMethod_Mouse);
    Interactive(overlay, lasers_);
    return true;
}

void Panes::Place(const Shown &s) {
    vr::HmdMatrix34_t m;
    const avatar::Vec col[4] = {s.at.right, s.at.up, s.at.out, s.at.centre};
    for (int c = 0; c < 4; ++c) m.m[0][c] = float(col[c].x), m.m[1][c] = float(col[c].y), m.m[2][c] = float(col[c].z);
    // the mouse scale is the shape SteamVR hits, whatever the texture's, and what its points are
    // in: metres (Frametop's docs/design.md)
    const vr::HmdVector2_t scale = {{float(s.at.w), float(s.at.h)}};
    vr::VROverlay()->SetOverlayMouseScale(s.overlay, &scale);
    vr::VROverlay()->SetOverlayWidthInMeters(s.overlay, float(s.at.w));
    vr::VROverlay()->SetOverlayTransformAbsolute(s.overlay, vr::TrackingUniverseStanding, &m);
}

void Panes::Update(const std::vector<paneplan::Pane> &want, int64_t nowNs) {
    if (!want.empty() && nowNs - checkedNs_ > kSceneNs) {
        // in a game the controllers are its own
        checkedNs_ = nowNs;
        const bool on = ftscene::Classify() == ftscene::Kind::None;
        if (on != lasers_) {
            lasers_ = on;
            for (const Shown &s : shown_) Interactive(s.overlay, on);
            for (vr::VROverlayHandle_t o : spare_) Interactive(o, on);
        }
    }
    for (auto it = shown_.begin(); it != shown_.end();) {
        const bool still = std::any_of(want.begin(), want.end(), [&](const paneplan::Pane &p) { return p.For(it->at); });
        if (still) {
            ++it;
            continue;
        }
        vr::VROverlay()->HideOverlay(it->overlay);
        spare_.push_back(it->overlay);
        it = shown_.erase(it);
    }
    for (const paneplan::Pane &p : want) {
        auto is = std::find_if(shown_.begin(), shown_.end(), [&](const Shown &s) { return s.at.For(p); });
        if (is != shown_.end()) {
            if (paneplan::Stale(is->at, p)) is->at = p, Place(*is);
            continue;
        }
        Shown s;
        s.at = p;
        if (!Make(s.overlay)) continue;
        // off a window SteamVR's dot is at the pane's depth, not the content's: framespace draws one
        // where the ray lands (chrome.h's Dot)
        vr::VROverlay()->SetOverlayFlag(s.overlay, vr::VROverlayFlags_HideLaserIntersection, !p.window);
        Place(s);
        vr::VROverlay()->ShowOverlay(s.overlay);
        Announce(s.overlay);
        shown_.push_back(s);
    }
}

void Panes::Free() {
    for (const Shown &s : shown_) vr::VROverlay()->DestroyOverlay(s.overlay);
    for (vr::VROverlayHandle_t o : spare_) vr::VROverlay()->DestroyOverlay(o);
    shown_.clear(), spare_.clear();
}

}  // namespace panes
