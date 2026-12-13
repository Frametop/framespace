// SteamVR's laser in the shared space (DESIGN.md, "Input"). Its laser mouse lands on the panes
// standing where the scenes do (panes.h), the way it lands on Frametop's panels, so every
// pointer Frametop has reaches the shared space by one road: a controller's laser, the 3D
// mouse, the gaze pointer and a hand's ray all drive that laser (Frametop's docs/design-input.md). A laser
// point on a pane and the pose of the device it came from make a ray into the room, and the
// left button is the press.
#pragma once

#include "input.h"
#include "grips.h"
#include "panes.h"

#include <openvr.h>

#include <cstdint>
#include <map>
#include <vector>

namespace laser {

class Laser {
public:
    // The panes' events since the last tick, read against the devices' poses now (the standing
    // universe). `eye` is the viewer's.
    void Tick(const std::vector<panes::Shown> &panes, const vr::TrackedDevicePose_t *poses, const avatar::Vec &eye, int64_t nowNs, const grips::Reader &grips);
    // A ray for each device on a pane now.
    std::vector<input::Pointer> Pointers() const { return pointers_; }

private:
    struct Device {
        vr::VROverlayHandle_t on = vr::k_ulOverlayHandleInvalid;   // the pane
        float dir[3] = {0, 0, -1};   // the ray, in the device's own space
        bool pressed = false;
        bool wasDown = false, letGo = false;   // pressed, and let go, since the last tick: the press is told first
        bool controller = false, grip = false;
        bool mouse = false;          // Frametop's 3D mouse
        int64_t lastNs = 0, trackedNs = 0;
        math34::M lastPose;
    };

    std::map<uint32_t, Device> devices_;
    std::vector<input::Pointer> pointers_;
};

}  // namespace laser
