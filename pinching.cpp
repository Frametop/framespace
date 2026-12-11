// When the hands pinch (pinching.h).
#include "pinching.h"

#include "fingers.h"

#include <algorithm>
#include <cstring>

namespace pinching {

// Whether a pinching hand's thumb and finger have parted, as it's now seen.
bool Pinching::Ends(Side &s, const handcut::Hand &h) {
    const float gap = h.pinchD[0];
    if (h.captureNs == s.seenNs) return false;
    const float opening = s.seenNs && h.captureNs > s.seenNs ? (gap - s.gap) / (float(h.captureNs - s.seenNs) / 1e9f) : 0;
    s.gap = gap, s.seenNs = h.captureNs, s.least = std::min(s.least, gap);
    s.wide = gap > std::max(kWide, s.least + kParted) ? s.wide + 1 : 0;
    return s.wide >= 2 || (gap > s.least + kParted && opening > kOpening);
}

void Pinching::Tick(const handcut::Gesture &left, const handcut::Gesture &right, const std::vector<handcut::Hand> &hands, const bool typing[2], int64_t nowNs) {
    pinches_.clear();
    for (int i = 0; i < 2; ++i) {
        Side &s = side_[i];
        const handcut::Gesture &g = i ? right : left;
        const auto hand = std::find_if(hands.begin(), hands.end(), [&](const handcut::Hand &h) { return h.right == (i == 1); });
        const bool seen = hand != hands.end();
        const bool going = g.tracked && g.down && !g.lost;
        if (typing[i]) {
            s.down = false, s.spent = going;
            continue;
        }
        if (seen) {
            s.atNs = nowNs;
            std::memcpy(s.at, hand->contact, sizeof s.at);
            if (s.down) {
                const bool over = g.tracked && !g.down && !g.lost;   // (lost with the hand in sight: it closed into a fist)
                if (Ends(s, *hand) || over) s.down = false, s.spent = going;
            } else {
                s.gap = hand->pinchD[0], s.seenNs = hand->captureNs;
                if (!going) s.spent = false;
                if (going && (!s.spent || s.gap < kAgain)) s.down = true, s.spent = false, s.least = s.gap, s.wide = 0;
            }
        } else if (!s.down || nowNs - s.atNs > kHoldNs) {
            s.down = s.spent = false;
            continue;
        }
        touch::Pinch p;
        p.hand = fingers::HandId(uint32_t(i)), p.down = s.down;
        std::memcpy(p.at, s.at, sizeof p.at);
        pinches_.push_back(p);
    }
}

}  // namespace pinching
