// SteamVR's laser in the shared space (DESIGN.md, "Input"). The sheet is an overlay SteamVR's
// laser mouse lands on, the way it lands on Frametop's panels, so every pointer Frametop has
// reaches the shared space by one road: a controller's laser, the 3D mouse, the gaze pointer and
// a hand's ray all drive that laser (docs/design-input.md). A laser point on the sheet and the
// pose of the device it came from make a ray into the room (laserplan.h), and the left button is
// the press. Only the parts of the sheet in front of a scene take the laser.
#pragma once

#include "input.h"
#include "laserplan.h"

#include <openvr.h>

#include <cstdint>
#include <map>
#include <vector>

namespace laser {

class Laser {
public:
    // `overlay` (the sheet) takes SteamVR's laser from now on.
    void Take(vr::VROverlayHandle_t overlay);
    // The overlay's events since the last tick, read against where the sheet stands (`g`) and the
    // devices' poses now (the standing universe).
    void Tick(const mirror::Glass &g, const vr::TrackedDevicePose_t *poses, int64_t nowNs);
    // Only the parts of the sheet in front of `scenes`, seen from `eye`, take the laser. Sent to
    // SteamVR only when they changed.
    void Mask(const mirror::Glass &g, const avatar::Vec &eye, const std::vector<world::Placed> &scenes);
    // A ray for each device on the sheet now.
    std::vector<input::Pointer> Pointers() const { return pointers_; }

private:
    struct Device {
        float dir[3] = {0, 0, -1};   // the ray, in the device's own space
        bool pressed = false;
        int64_t lastNs = 0;
    };

    vr::VROverlayHandle_t overlay_ = vr::k_ulOverlayHandleInvalid;
    std::map<uint32_t, Device> devices_;
    std::vector<input::Pointer> pointers_;
    std::vector<laserplan::Rect> mask_;
    bool masked_ = false;
};

}  // namespace laser
