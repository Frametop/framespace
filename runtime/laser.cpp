// SteamVR's laser on the panes (laser.h).
#include "laser.h"

#include "../lib/steamvr/vrdevices.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace laser {

namespace {

constexpr int64_t kGoneNs = 2'000'000'000;   // a device whose laser hasn't moved on a pane this long has left it, if SteamVR never said so...
constexpr int64_t kHeldNs = 30'000'000'000;  // ...and one pressing, should its release never come

bool Gripping(uint32_t device) {
    vr::VRControllerState_t state{};
    return vr::VRSystem()->GetControllerState(device, &state, sizeof state) &&
           (state.ulButtonPressed & vr::ButtonMaskFromId(vr::k_EButton_Grip));
}

}  // namespace

void Laser::Tick(const std::vector<panes::Shown> &panes, const vr::TrackedDevicePose_t *poses, const avatar::Vec &eye, int64_t nowNs) {
    for (auto &d : devices_) {
        if (d.second.letGo) d.second.pressed = false;
        d.second.letGo = d.second.wasDown = false;
    }
    for (const panes::Shown &pane : panes) {
        vr::VREvent_t ev;
        while (vr::VROverlay()->PollNextOverlayEvent(pane.overlay, &ev, sizeof ev)) {
            if (ev.eventType == vr::VREvent_FocusLeave) {
                // off this pane: a device pressing keeps its ray till it lets go
                for (auto it = devices_.begin(); it != devices_.end();)
                    it = it->second.on == pane.overlay && !it->second.pressed && !it->second.grip ? devices_.erase(it) : std::next(it);
                continue;
            }
            const uint32_t dev = ev.trackedDeviceIndex;
            const bool move = ev.eventType == vr::VREvent_MouseMove, down = ev.eventType == vr::VREvent_MouseButtonDown,
                       up = ev.eventType == vr::VREvent_MouseButtonUp;
            if ((!move && !down && !up) || dev >= vr::k_unMaxTrackedDeviceCount || !poses[dev].bPoseIsValid) continue;
            auto found = devices_.find(dev);
            if (found == devices_.end()) {
                found = devices_.emplace(dev, Device()).first;
                char type[128]{}, model[128]{};
                auto *system = vr::VRSystem();
                system->GetStringTrackedDeviceProperty(dev, vr::Prop_ControllerType_String, type, sizeof type);
                system->GetStringTrackedDeviceProperty(dev, vr::Prop_ModelNumber_String, model, sizeof model);
                found->second.mouse = ftdev::IsPointer(type);
                found->second.controller = system->GetTrackedDeviceClass(dev) == vr::TrackedDeviceClass_Controller &&
                    *type && *model && ftdev::IsHeld(type, model);
            }
            Device &s = found->second;
            s.lastNs = nowNs;
            if (!s.pressed && !s.grip) {
                // While it's pressed the ray stays as it was in the device: the laser is fixed to it,
                // and the pane under it may be moving with the scene it's carrying.
                const auto &m = poses[dev].mDeviceToAbsoluteTracking.m;
                const avatar::Vec at = paneplan::At(pane.at, ev.data.mouse.x, ev.data.mouse.y);
                const double d[3] = {at.x - m[0][3], at.y - m[1][3], at.z - m[2][3]};
                for (int k = 0; k < 3; ++k) s.dir[k] = float(m[0][k] * d[0] + m[1][k] * d[1] + m[2][k] * d[2]);   // into the device's space
                s.on = pane.overlay;
            }
            if (ev.data.mouse.button == vr::VRMouseButton_Left) {
                if (down) s.pressed = s.wasDown = true, s.letGo = false;
                if (up && s.wasDown) s.letGo = true;
                else if (up) s.pressed = false;
            }
        }
    }
    pointers_.clear();
    for (auto it = devices_.begin(); it != devices_.end();) {
        Device &s = it->second;
        s.grip = s.controller && Gripping(it->first);
        const vr::TrackedDevicePose_t &p = poses[it->first];
        const bool there = std::any_of(panes.begin(), panes.end(), [&](const panes::Shown &o) { return o.overlay == s.on; });
        if (!there || !p.bPoseIsValid || nowNs - s.lastNs > ((s.pressed || s.grip) ? kHeldNs : kGoneNs)) {
            it = devices_.erase(it);
            continue;
        }
        const auto &m = p.mDeviceToAbsoluteTracking.m;
        input::Pointer ptr;
        ptr.posed = s.controller;
        ptr.grip = s.grip;
        if (ptr.posed) std::memcpy(ptr.device.m, m, sizeof ptr.device.m);
        ptr.id = it->first, ptr.source = FT_SRC_CONTROLLER, ptr.pressed = s.pressed;
        for (int k = 0; k < 3; ++k) {
            ptr.origin[k] = m[k][3];
            ptr.dir[k] = m[k][0] * s.dir[0] + m[k][1] * s.dir[1] + m[k][2] * s.dir[2];   // follows the device as it turns
        }
        if (s.mouse) {
            // The 3D mouse's device is put just in front of what its cursor is on, on the line from
            // the viewer: its ray starts back at them, so what stands out from a pane is met too.
            const double off = std::sqrt(std::pow(eye.x - m[0][3], 2) + std::pow(eye.y - m[1][3], 2) + std::pow(eye.z - m[2][3], 2));
            const double len = std::sqrt(double(ptr.dir[0]) * ptr.dir[0] + double(ptr.dir[1]) * ptr.dir[1] + double(ptr.dir[2]) * ptr.dir[2]);
            for (int k = 0; k < 3 && len > 1e-9; ++k) ptr.origin[k] -= float(ptr.dir[k] / len * off);
        }
        pointers_.push_back(ptr);
        ++it;
    }
}

}  // namespace laser
