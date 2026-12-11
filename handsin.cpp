// The wearer's hands in the shared space (handsin.h).
#include "handsin.h"

#include <cstring>

namespace handsin {

void HandsIn::Tick(const handcut::Mat *head, int64_t nowNs, const std::vector<world::Placed> &scenes) {
    seen_.clear(), pinches_.clear();
    const bool *typing = typing_.Held(nowNs);
    const bool tracked = head && hands_.Update(*head, nowNs);
    if (tracked) {
        // as the cameras saw them: a press goes by where a finger was, not where it may be by now
        for (const handcut::Hand &h : hands_.seen()) {
            fingers::Hand hand;
            hand.id = h.id, hand.right = h.right;
            std::memcpy(hand.p, h.p, sizeof hand.p);
            seen_.push_back(hand);
        }
        for (int side = 0; side < 2; ++side) {
            const handcut::Gesture &g = hands_.pinch(side);
            if (!g.tracked || g.lost || typing[side]) continue;
            touch::Pinch p;
            p.hand = fingers::HandId(g.handId), p.down = g.down;
            // (the file's own point is at the knuckles: steadier, but not where the fingers meet)
            for (const handcut::Hand &h : hands_.seen())
                if (h.id == g.handId) std::memcpy(p.at, h.contact, sizeof p.at), pinches_.push_back(p);
        }
    }
    fingers_.Tick(seen_, hands_.frame(), typing);
    // ...and the holes go where the eyes will see them
    veil_.Tick(tracked ? hands_.shown() : std::vector<handcut::Hand>(), scenes);
}

}  // namespace handsin
