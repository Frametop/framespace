// A hand from SteamVR as the shared space has hands: SteamVR's skeleton (31 bones in model space,
// which is its device's frame) turned into 21 joints in the head frame, indexed like MediaPipe's
// landmarks, each with OpenXR's joint frame (../frametop/fh_hands.h: -Z along the bone toward the
// fingertip, +Y out of the back of the hand). Any tracker that gives SteamVR a hand skeleton comes
// through here. Plain math with no OpenVR, so runtime/tests/steamhands-test.cpp checks it offline.
//
// SteamVR's bones (openvr.h, HandSkeletonBone): 0 root, 1 wrist, the thumb 2-5 (metacarpal,
// proximal, distal, tip), then per finger its metacarpal to its tip (index 6-10, middle 11-15,
// ring 16-20, little 21-25); 26-30 are aux bones. A bone is where it starts, so the joint at a
// landmark is the bone that starts there: the thumb's CMC is its metacarpal, a finger's knuckle
// its proximal bone (MediaPipe has no landmark at a finger's metacarpal, near the wrist).
//
// SteamVR's bone frames aren't OpenXR's: a right hand's bones run along -X, a left hand's along
// +X. The fixed turns between the two are Monado's (src/xrt/drivers/steamvr_lh device.cpp:
// right_hand_rotate, left_hand_rotate and the wrist's), which is what OpenXR apps on SteamVR
// trackers already see.
#pragma once

#include "../frametop/fh_hands.h"

#include <cmath>

namespace steamhands {

constexpr int kBones = 31;

// The SteamVR bone at each landmark (0 wrist, 1-4 thumb, 5-8 index, 9-12 middle, 13-16 ring,
// 17-20 little finger).
constexpr int kLandmarkBone[21] = {1, 2, 3, 4, 5, 7, 8, 9, 10, 12, 13, 14, 15, 17, 18, 19, 20, 22, 23, 24, 25};

struct Quat {
    double x = 0, y = 0, z = 0, w = 1;
};

// One bone in model space: where it starts and how it's turned.
struct Bone {
    double p[3] = {0, 0, 0};
    Quat q;
};

// b first, then a.
inline Quat operator*(const Quat &a, const Quat &b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat Conj(const Quat &q) { return {-q.x, -q.y, -q.z, q.w}; }
inline Quat Unit(const Quat &q) {
    const double n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return n > 1e-12 && std::isfinite(n) ? Quat{q.x / n, q.y / n, q.z / n, q.w / n} : Quat{};
}
inline Quat AxisAngle(double x, double y, double z, double degrees) {
    const double half = degrees * M_PI / 360, s = std::sin(half);
    return {x * s, y * s, z * s, std::cos(half)};
}
inline void Rotate(const Quat &q, const double v[3], double out[3]) {
    const Quat r = q * Quat{v[0], v[1], v[2], 0} * Conj(q);
    out[0] = r.x, out[1] = r.y, out[2] = r.z;
}

// The turn of a rigid 3x4 pose (anything with `float m[3][4]`, as vr::HmdMatrix34_t).
template <class Mat>
inline Quat TurnOf(const Mat &m) {
    const double a = m.m[0][0], b = m.m[1][1], c = m.m[2][2], tr = a + b + c;
    Quat q;
    if (tr > 0) {
        const double s = std::sqrt(tr + 1) * 2;
        q = {(m.m[2][1] - m.m[1][2]) / s, (m.m[0][2] - m.m[2][0]) / s, (m.m[1][0] - m.m[0][1]) / s, s / 4};
    } else if (a > b && a > c) {
        const double s = std::sqrt(1 + a - b - c) * 2;
        q = {s / 4, (m.m[0][1] + m.m[1][0]) / s, (m.m[0][2] + m.m[2][0]) / s, (m.m[2][1] - m.m[1][2]) / s};
    } else if (b > c) {
        const double s = std::sqrt(1 + b - a - c) * 2;
        q = {(m.m[0][1] + m.m[1][0]) / s, s / 4, (m.m[1][2] + m.m[2][1]) / s, (m.m[0][2] - m.m[2][0]) / s};
    } else {
        const double s = std::sqrt(1 + c - a - b) * 2;
        q = {(m.m[0][2] + m.m[2][0]) / s, (m.m[1][2] + m.m[2][1]) / s, s / 4, (m.m[1][0] - m.m[0][1]) / s};
    }
    return Unit(q);
}

// OpenXR's joint frame = SteamVR's bone frame * these.
inline Quat FingerTurn(bool right) {
    const Quat ry = AxisAngle(0, 1, 0, 90);
    return right ? ry : AxisAngle(0, 0, 1, 180) * ry;
}
inline Quat WristTurn(bool right) {
    return right ? AxisAngle(0, 0, 1, 90) * AxisAngle(0, 1, 0, 180) : AxisAngle(1, 0, 0, 180) * AxisAngle(0, 0, 1, -90);
}

// bones: the skeleton in model space. device, head: the hand device's and the headset's poses in
// one tracking universe. out: the 21 joints in the head frame (OpenVR's HMD frame: +x right, +y
// up, -z forward), metres; their radii are left 0 (the reader's own).
template <class Mat>
inline void JointsInHead(const Bone bones[kBones], bool right, const Mat &device, const Mat &head, fh_joint_t out[21]) {
    const Quat fromRoom = Conj(TurnOf(head)), dev = TurnOf(device);
    const Quat finger = FingerTurn(right), wrist = WristTurn(right);
    for (int i = 0; i < 21; ++i) {
        const Bone &b = bones[kLandmarkBone[i]];
        double room[3], rel[3], at[3];
        for (int r = 0; r < 3; ++r) room[r] = device.m[r][0] * b.p[0] + device.m[r][1] * b.p[1] + device.m[r][2] * b.p[2] + device.m[r][3];
        for (int r = 0; r < 3; ++r) rel[r] = room[r] - head.m[r][3];
        Rotate(fromRoom, rel, at);
        const Quat q = Unit(fromRoom * dev * Unit(b.q) * (i == 0 ? wrist : finger));
        out[i] = fh_joint_t{{float(at[0]), float(at[1]), float(at[2])}, 0, {float(q.x), float(q.y), float(q.z), float(q.w)}};
    }
}

}  // namespace steamhands
