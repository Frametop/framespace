// When a hand from SteamVR pinches: its thumb's and index finger's tips closing within kBeginM
// begin one, and opening past kEndM end it (the gap between keeps it from flickering), as
// Frametop's tracker tells its own (../frametop/fh_gestures.h, whose slot this fills). A skeleton
// says nothing of pinches, so they're found here, the same for every tracker. No OpenVR.
#pragma once

#include "../frametop/fh_gestures.h"

#include <algorithm>
#include <cstring>

namespace steamhands {

constexpr float kBeginM = 0.020f, kEndM = 0.045f;   // Frametop's own
constexpr uint64_t kLostNs = 200'000'000;           // a pinching hand out of sight this long has let go

class Pinch {
public:
    // Once per reading. tracked: the hand is seen; then `gap` is its thumb tip to its index tip
    // and `point` between its index and middle knuckles, both as the feed has them (head frame, m).
    void Tick(bool tracked, uint32_t id, float gap, const float point[3], uint64_t ns) {
        if (!tracked) {
            slot_.flags &= ~uint32_t(FH_PINCH_TRACKED);
            if ((slot_.flags & FH_PINCH_DOWN) && ns - seenNs_ > kLostNs) End(ns, true);
            return;
        }
        seenNs_ = ns;
        const bool down = slot_.flags & FH_PINCH_DOWN;
        slot_.flags |= FH_PINCH_TRACKED;
        slot_.hand_id = id, slot_.distance = gap;
        slot_.strength = std::clamp((kEndM - gap) / (kEndM - kBeginM), 0.0f, 1.0f);
        std::memcpy(slot_.point, point, sizeof slot_.point);
        if (!down && gap < kBeginM) {
            slot_.flags = FH_PINCH_TRACKED | FH_PINCH_DOWN;
            ++slot_.begins, slot_.begin_ns = ns;
            std::memcpy(slot_.begin_point, point, sizeof slot_.begin_point);
        } else if (down && gap > kEndM) {
            End(ns, false);
        }
    }
    const fh_pinch_t &slot() const { return slot_; }

private:
    void End(uint64_t ns, bool lost) {
        slot_.flags &= ~uint32_t(FH_PINCH_DOWN);
        if (lost) slot_.flags |= FH_PINCH_LOST;
        ++slot_.ends, slot_.end_ns = ns;
    }
    fh_pinch_t slot_{};
    uint64_t seenNs_ = 0;
};

}  // namespace steamhands
