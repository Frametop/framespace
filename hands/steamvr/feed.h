// SteamVR's hands as the open feed: a reading of both hands' joints (bones.h) written as the
// hands and gestures a tracker publishes (../frametop/fh_hands.h version 2, fh_gestures.h), so the
// shared space takes them in the one way it takes any hands (handcut::Hands::Feed). No OpenVR.
#pragma once

#include "../frametop/fh_gestures.h"
#include "../frametop/fh_hands.h"
#include "pinch.h"

#include <cmath>
#include <cstring>

namespace steamhands {

struct Side {
    bool tracked = false;   // a tracked hand is seen on this side now
    fh_joint_t joint[21]{}; // head frame (bones.h)
};

struct Reading {
    Side side[2];   // 0 left, 1 right
};

// A hand's id in the feed: one per side, the same for as long as this runs.
constexpr uint32_t kHandId[2] = {0x53560001u, 0x53560002u};

class Feed {
public:
    // The reading taken at `ns` (CLOCK_MONOTONIC), with the head's pose of that moment.
    void Build(const Reading &r, uint64_t ns) {
        const uint64_t seq = hands_.v1.seq + 2;
        std::memset(&hands_, 0, sizeof hands_);
        fh_hands_t &v1 = hands_.v1;
        std::memcpy(v1.magic, FH_HANDS_MAGIC, 8);
        v1.version = 2, v1.size = sizeof hands_, v1.seq = seq;
        v1.capture_ns = v1.publish_ns = ns;
        for (int s = 0; s < 2; ++s) {
            const Side &in = r.side[s];
            float gap = 0, point[3] = {};
            if (in.tracked) {
                const uint32_t k = v1.nhands++;
                fh_hand_t &h = v1.hands[k];
                fh_hand_fit_t &f = hands_.fits[k];
                h.id = f.id = kHandId[s];
                h.flags = (s ? FH_HAND_RIGHT : 0) | FH_HAND_STEREO;
                h.confidence = 1;
                f.flags = FH_FIT_VALID | FH_FIT_SETTLED | (s ? FH_FIT_RIGHT : 0);
                f.tracked_ns = ns;
                for (int j = 0; j < 21; ++j) {
                    f.joints[j] = in.joint[j];
                    std::memcpy(h.pts[j], in.joint[j].p, sizeof h.pts[j]);
                }
                for (int b = 0; b < 20; ++b) f.bone_len[b] = Apart(h.pts[b % 4 == 0 ? 0 : b], h.pts[b + 1]);
                // no arm from a skeleton: the forearm carries on along the hand's axis
                const float along = Apart(h.pts[0], h.pts[9]) + 1e-9f;
                for (int i = 0; i < 3; ++i) {
                    f.elbow[i] = h.pts[0][i] + (h.pts[0][i] - h.pts[9][i]) / along * 0.25f;
                    f.pinch_point[i] = point[i] = (h.pts[5][i] + h.pts[9][i]) / 2;
                    f.contact[i] = (h.pts[4][i] + h.pts[8][i]) / 2;
                }
                f.pinch_d[0] = gap = Apart(h.pts[4], h.pts[8]), f.pinch_d[1] = Apart(h.pts[4], h.pts[12]);
                f.settled = 1;
            }
            pinch_[s].Tick(in.tracked, kHandId[s], gap, point, ns);
        }
        std::memset(&gestures_, 0, sizeof gestures_);
        std::memcpy(gestures_.magic, FH_GESTURES_MAGIC, 8);
        gestures_.version = FH_GESTURES_VERSION, gestures_.size = sizeof gestures_, gestures_.seq = seq;
        gestures_.capture_ns = gestures_.publish_ns = ns;
        gestures_.begin_m = kBeginM, gestures_.end_m = kEndM;
        for (int s = 0; s < 2; ++s) gestures_.pinch[s] = pinch_[s].slot();
        std::strncpy(gestures_.producer, "framespace", sizeof gestures_.producer - 1);
    }

    const fh_hands_v2_t &hands() const { return hands_; }
    const fh_gestures_t &gestures() const { return gestures_; }

private:
    static float Apart(const float a[3], const float b[3]) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
    fh_hands_v2_t hands_{};
    fh_gestures_t gestures_{};
    Pinch pinch_[2];
};

}  // namespace steamhands
