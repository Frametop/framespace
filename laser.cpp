// SteamVR's laser on the sheet (laser.h).
#include "laser.h"

#include <cmath>

namespace laser {

namespace {

constexpr int64_t kGoneNs = 250'000'000;   // a device whose laser hasn't moved on the sheet this long, not pressing, has left it
constexpr int64_t kHeldNs = 5'000'000'000;   // ...and one pressing, should its release never come

}  // namespace

void Laser::Take(vr::VROverlayHandle_t overlay) {
    overlay_ = overlay;
    if (overlay_ == vr::k_ulOverlayHandleInvalid) return;
    vr::VROverlay()->SetOverlayInputMethod(overlay_, vr::VROverlayInputMethod_Mouse);
    const vr::HmdVector2_t scale = {{1, 1}};
    vr::VROverlay()->SetOverlayMouseScale(overlay_, &scale);
}

void Laser::Tick(const mirror::Glass &g, const vr::TrackedDevicePose_t *poses, int64_t nowNs) {
    vr::VREvent_t ev;
    while (overlay_ != vr::k_ulOverlayHandleInvalid && vr::VROverlay()->PollNextOverlayEvent(overlay_, &ev, sizeof ev)) {
        const uint32_t dev = ev.trackedDeviceIndex;
        if (dev >= vr::k_unMaxTrackedDeviceCount) continue;
        const bool move = ev.eventType == vr::VREvent_MouseMove, down = ev.eventType == vr::VREvent_MouseButtonDown,
                   up = ev.eventType == vr::VREvent_MouseButtonUp;
        if (!move && !down && !up) continue;
        const vr::TrackedDevicePose_t &p = poses[dev];
        if (!p.bPoseIsValid) continue;
        const auto &m = p.mDeviceToAbsoluteTracking.m;
        const avatar::Vec at = laserplan::At(g, ev.data.mouse.x, ev.data.mouse.y);
        const double d[3] = {at.x - m[0][3], at.y - m[1][3], at.z - m[2][3]};
        Device &s = devices_[dev];
        for (int k = 0; k < 3; ++k) s.dir[k] = float(m[0][k] * d[0] + m[1][k] * d[1] + m[2][k] * d[2]);   // into the device's space
        s.lastNs = nowNs;
        if (ev.data.mouse.button == vr::VRMouseButton_Left) {
            if (down) s.pressed = true;
            if (up) s.pressed = false;
        }
    }
    pointers_.clear();
    for (auto it = devices_.begin(); it != devices_.end();) {
        const Device &s = it->second;
        const vr::TrackedDevicePose_t &p = poses[it->first];
        if (!p.bPoseIsValid || nowNs - s.lastNs > (s.pressed ? kHeldNs : kGoneNs)) {
            it = devices_.erase(it);
            continue;
        }
        const auto &m = p.mDeviceToAbsoluteTracking.m;
        input::Pointer ptr;
        ptr.id = it->first, ptr.source = FT_SRC_CONTROLLER, ptr.pressed = s.pressed;
        for (int k = 0; k < 3; ++k) {
            ptr.origin[k] = m[k][3];
            ptr.dir[k] = m[k][0] * s.dir[0] + m[k][1] * s.dir[1] + m[k][2] * s.dir[2];   // follows the device as it turns
        }
        pointers_.push_back(ptr);
        ++it;
    }
}

void Laser::Mask(const mirror::Glass &g, const avatar::Vec &eye, const std::vector<world::Placed> &scenes) {
    if (overlay_ == vr::k_ulOverlayHandleInvalid) return;
    std::vector<laserplan::Rect> mask = laserplan::Mask(g, eye, scenes);
    if (mask.empty()) mask.push_back(laserplan::Rect{0, 0, 0, 0});   // none: an empty mask would be the whole sheet
    bool same = masked_ && mask.size() == mask_.size();
    for (size_t i = 0; same && i < mask.size(); ++i)
        same = std::fabs(mask[i].x - mask_[i].x) < 0.005f && std::fabs(mask[i].y - mask_[i].y) < 0.005f && std::fabs(mask[i].w - mask_[i].w) < 0.005f &&
               std::fabs(mask[i].h - mask_[i].h) < 0.005f;
    if (same) return;
    std::vector<vr::VROverlayIntersectionMaskPrimitive_t> prims;
    for (const laserplan::Rect &r : mask) {
        vr::VROverlayIntersectionMaskPrimitive_t m{};
        m.m_nPrimitiveType = vr::OverlayIntersectionPrimitiveType_Rectangle;
        m.m_Primitive.m_Rectangle = {r.x, r.y, r.w, r.h};
        prims.push_back(m);
    }
    vr::VROverlay()->SetOverlayIntersectionMask(overlay_, prims.data(), uint32_t(prims.size()));
    mask_ = mask, masked_ = true;
}

}  // namespace laser
