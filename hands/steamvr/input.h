// The wearer's hands from SteamVR: whichever tracker gives SteamVR a tracked hand's skeleton
// (Frametop's hand controllers, UmeFrame's fht_hand devices, any other driver's), read through
// SteamVR's input system with the action manifest in actions/. The one file here that talks to
// OpenVR; the caller has SteamVR open already (vr::VR_Init, as an overlay).
//
// SteamVR gives input only to the app with input focus, which an overlay never has, so the
// action set goes at the overlays' global priority while no game runs. That needs SteamVR's
// "Enable global input from overlays" setting (steamvr/globalActionSetPriority), which Open turns
// on when it's off. While a game runs its skeletons are left to it.
//
// A held controller has a skeleton too, made up from its buttons. Only a tracked hand counts: a
// skeleton SteamVR says is fully tracked, or a device known to be a bare hand (lib/steamvr/vrdevices.h).
//
// What SteamVR won't do (measured on the Frame, 2026-12-11): it gives no app any input, skeletons
// among it, while its dashboard is open or its lasers are on, and they're on whenever an overlay
// that takes them is in sight: one of the shared space's windows (runtime/panes.cpp), a Frametop
// panel. IsInputAvailable was false in every such state, global priority or not, and SteamVR's
// local web socket carries buttons but no bones. So on the Frame these hands arrive only while
// nothing that takes a laser is up, and the feed (../frametop/fh_hands.md) is the way that always
// works. Seen() says when SteamVR is holding input back.
#pragma once

#include "feed.h"

#include <openvr.h>

#include <cstdint>
#include <string>

namespace steamhands {

class Input {
public:
    // manifest: the absolute path of actions/framespace_actions.json. False, with why, when
    // SteamVR won't take it.
    bool Open(const std::string &manifest, std::string &err);
    bool open() const { return open_; }
    // Update both action sets together. A negative value is no reading.
    void Update(bool hands, bool grab);
    float grip(uint32_t device) const { return open_ && grabActive_ ? pull_[device] : -1; }
    // poses: every device's pose now, in the standing universe (the head's among them).
    Reading Read(const vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount], int64_t nowNs);
    // What the last reading had on each side, for the log: the device's controller type, and why
    // it wasn't taken when it wasn't; "none" with no skeleton from SteamVR at all.
    std::string Seen() const;

private:
    void Scan();
    bool open_ = false;
    vr::VRActionSetHandle_t set_ = vr::k_ulInvalidActionSetHandle;
    bool grabActive_ = false;
    vr::VRActionSetHandle_t grabSet_ = vr::k_ulInvalidActionSetHandle;
    vr::VRActionHandle_t grips_[2]{};
    float pull_[vr::k_unMaxTrackedDeviceCount]{};
    vr::VRActionHandle_t skeleton_[2] = {vr::k_ulInvalidActionHandle, vr::k_ulInvalidActionHandle};
    bool bare_[vr::k_unMaxTrackedDeviceCount] = {};   // the devices known to be bare hands
    int64_t scannedNs_ = 0;
    std::string seen_[2] = {"not read", "not read"};
};

}  // namespace steamhands
