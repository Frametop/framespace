// When each of the wearer's hands pinches, for the shared space. It begins when ft-hands says it
// does (its gestures file); it ends when ft-hands says so, or as soon as the thumb and finger
// clearly part, which is sooner; and a hand out of the cameras' sight for a moment goes on
// holding what it held. No SteamVR (tests/hands-test.cpp).
#pragma once

#include "../hands/frametop/handcut.h"
#include "touch.h"

#include <cstdint>
#include <vector>

namespace pinching {

constexpr float kParted = 0.025f;    // metres further apart than they closed to, opening fast: let go
constexpr float kWide = 0.045f;      // ...or twice seen at least this far apart
constexpr float kOpening = 0.15f;    // metres a second: fast
constexpr float kAgain = 0.018f;     // after that, together again
constexpr int64_t kHoldNs = 500'000'000;   // a hand out of sight holds on this long

class Pinching {
public:
    // Each side's gesture, the hands (one a side, held steady: steady.h), and the hands (left,
    // right) typing on a real keyboard, which pinch nothing.
    void Tick(const handcut::Gesture &left, const handcut::Gesture &right, const std::vector<handcut::Hand> &hands, const bool typing[2], int64_t nowNs);
    const std::vector<touch::Pinch> &pinches() const { return pinches_; }

private:
    struct Side {
        bool down = false;
        bool spent = false;       // let go of, with the gesture still going on
        float least = 0;          // how near the thumb and finger have been
        float gap = 0;            // ...and are
        int wide = 0;             // times in a row they were seen wide apart
        int64_t seenNs = 0, atNs = 0;   // the hand's last sighting (its cameras' clock), and when it was told of
        float at[3] = {};
    };
    static bool Ends(Side &s, const handcut::Hand &h);

    Side side_[2];
    std::vector<touch::Pinch> pinches_;
};

}  // namespace pinching
