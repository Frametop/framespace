// The wearer's hands from SteamVR (input.h).
#include "input.h"

#include "../../lib/steamvr/vrdevices.h"
#include "bones.h"

#include <cstdio>

namespace steamhands {

namespace {

constexpr const char *kActionSet = "/actions/framespace";
constexpr const char *kSkeleton[2] = {"/actions/framespace/in/skeleton_left", "/actions/framespace/in/skeleton_right"};
constexpr int64_t kScanNs = 1'000'000'000;   // which devices are bare hands is looked up this often

bool Running(const vr::TrackedDevicePose_t &p) { return p.bDeviceIsConnected && p.bPoseIsValid && p.eTrackingResult == vr::TrackingResult_Running_OK; }

std::string Prop(vr::TrackedDeviceIndex_t i, vr::ETrackedDeviceProperty prop) {
    char text[128] = "";
    vr::VRSystem()->GetStringTrackedDeviceProperty(i, prop, text, sizeof text);
    return text;
}

}  // namespace

bool Input::Open(const std::string &manifest, std::string &err) {
    open_ = false;
    if (!vr::VRInput() || !vr::VRSettings()) return err = "SteamVR has no input system", false;
    if (vr::VRInput()->SetActionManifestPath(manifest.c_str()) != vr::VRInputError_None ||
        vr::VRInput()->GetActionSetHandle(kActionSet, &set_) != vr::VRInputError_None ||
        vr::VRInput()->GetActionHandle(kSkeleton[0], &skeleton_[0]) != vr::VRInputError_None ||
        vr::VRInput()->GetActionHandle(kSkeleton[1], &skeleton_[1]) != vr::VRInputError_None)
        return err = "SteamVR refused the action manifest " + manifest, false;
    if (vr::VRInput()->GetActionSetHandle("/actions/grab", &grabSet_) != vr::VRInputError_None ||
        vr::VRInput()->GetActionHandle("/actions/grab/in/left", &grips_[0]) != vr::VRInputError_None ||
        vr::VRInput()->GetActionHandle("/actions/grab/in/right", &grips_[1]) != vr::VRInputError_None)
        grabSet_ = vr::k_ulInvalidActionSetHandle;
    vr::EVRSettingsError e = vr::VRSettingsError_None;
    if (!vr::VRSettings()->GetBool("steamvr", "globalActionSetPriority", &e)) {
        vr::VRSettings()->SetBool("steamvr", "globalActionSetPriority", true);
        std::printf("framespace: turned on SteamVR's \"Enable global input from overlays\", which reading hands needs\n");
    }
    return open_ = true;
}

void Input::Scan() {
    for (vr::TrackedDeviceIndex_t i = 0; i < vr::k_unMaxTrackedDeviceCount; ++i)
        bare_[i] = vr::VRSystem()->IsTrackedDeviceConnected(i) &&
                   ftdev::IsBareHand(Prop(i, vr::Prop_ControllerType_String).c_str(), Prop(i, vr::Prop_ModelNumber_String).c_str());
}

void Input::Update(bool hands, bool grab) {
    if (!open_) return;
    vr::VRActiveActionSet_t active[2]{};
    uint32_t count = 0;
    if (hands) active[count++].ulActionSet = set_;
    grab = grab && grabSet_ != vr::k_ulInvalidActionSetHandle;
    if (grab) active[count++].ulActionSet = grabSet_;
    if (!count && !grabActive_) return;
    grabActive_ = false;
    if (vr::VRApplications()->GetCurrentSceneProcessId() == 0)
        for (uint32_t i = 0; i < count; ++i) active[i].nPriority = vr::k_nActionSetOverlayGlobalPriorityMin;
    auto *input = vr::VRInput();
    if (input->UpdateActionState(active, sizeof active[0], count) != vr::VRInputError_None || !grab) return;
    grabActive_ = true;
    for (float &value : pull_) value = -1;
    for (auto action : grips_) {
        vr::InputAnalogActionData_t data{};
        vr::InputOriginInfo_t origin{};
        if (input->GetAnalogActionData(action, &data, sizeof data, vr::k_ulInvalidInputValueHandle) == vr::VRInputError_None &&
            data.bActive && input->GetOriginTrackedDeviceInfo(data.activeOrigin, &origin, sizeof origin) == vr::VRInputError_None &&
            origin.trackedDeviceIndex < vr::k_unMaxTrackedDeviceCount)
            pull_[origin.trackedDeviceIndex] = data.x;
    }
}

Reading Input::Read(const vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount], int64_t nowNs) {
    Reading out;
    seen_[0] = seen_[1] = "not read";
    if (!open_) return out;
    if (!scannedNs_ || nowNs - scannedNs_ > kScanNs) Scan(), scannedNs_ = nowNs;
    const vr::TrackedDevicePose_t &hmd = poses[vr::k_unTrackedDeviceIndex_Hmd];
    if (!hmd.bPoseIsValid) return out;
    // SteamVR's own lasers and dashboard take every app's input while they're up (input.h)
    seen_[0] = seen_[1] = vr::VRSystem()->IsInputAvailable() ? "none" : "none, SteamVR gives apps no input now";

    for (int s = 0; s < 2; ++s) {
        vr::InputSkeletalActionData_t data{};
        if (vr::VRInput()->GetSkeletalActionData(skeleton_[s], &data, sizeof data) != vr::VRInputError_None || !data.bActive) continue;
        vr::InputOriginInfo_t origin{};
        if (vr::VRInput()->GetOriginTrackedDeviceInfo(data.activeOrigin, &origin, sizeof origin) != vr::VRInputError_None) continue;
        const vr::TrackedDeviceIndex_t dev = origin.trackedDeviceIndex;
        if (dev >= vr::k_unMaxTrackedDeviceCount) continue;
        const std::string type = Prop(dev, vr::Prop_ControllerType_String);
        seen_[s] = type + ", out of sight";
        if (!Running(poses[dev])) continue;
        vr::EVRSkeletalTrackingLevel level = vr::VRSkeletalTracking_Estimated;
        vr::VRInput()->GetSkeletalTrackingLevel(skeleton_[s], &level);
        seen_[s] = type + ", a held controller";
        if (!bare_[dev] && level != vr::VRSkeletalTracking_Full) continue;   // its made-up hand
        vr::VRBoneTransform_t bones[kBones];
        if (vr::VRInput()->GetSkeletalBoneData(skeleton_[s], vr::VRSkeletalTransformSpace_Model, vr::VRSkeletalMotionRange_WithoutController, bones,
                                               kBones) != vr::VRInputError_None)
            continue;
        Bone model[kBones];
        for (int b = 0; b < kBones; ++b) {
            for (int i = 0; i < 3; ++i) model[b].p[i] = bones[b].position.v[i];
            model[b].q = {bones[b].orientation.x, bones[b].orientation.y, bones[b].orientation.z, bones[b].orientation.w};
        }
        JointsInHead(model, s == 1, poses[dev].mDeviceToAbsoluteTracking, hmd.mDeviceToAbsoluteTracking, out.side[s].joint);
        out.side[s].tracked = true, seen_[s] = type;
    }
    return out;
}

std::string Input::Seen() const {
    return "left: " + seen_[0] + "; right: " + seen_[1];
}

}  // namespace steamhands
