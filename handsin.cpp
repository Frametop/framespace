// The wearer's hands in the shared space (handsin.h).
#include "handsin.h"

#include <cstring>

namespace handsin {

void HandsIn::Tick(const handcut::Mat *head, int64_t nowNs) {
    const bool *typing = typing_.Held(nowNs);
    const bool tracked = head && hands_.Update(*head, nowNs);
    const std::vector<handcut::Hand> none;
    steady_.Tick(tracked ? hands_.seen() : none);
    seen_.clear();
    // as the cameras saw them: a press goes by where a finger was, not where it may be by now
    for (const handcut::Hand &h : steady_.hands()) {
        fingers::Hand hand;
        hand.id = h.id, hand.right = h.right;
        std::memcpy(hand.p, h.p, sizeof hand.p);
        seen_.push_back(hand);
    }
    pinching_.Tick(hands_.pinch(0), hands_.pinch(1), steady_.hands(), typing, nowNs);
    fingers_.Tick(seen_, hands_.frame(), typing);
    // ...and what's over the hands goes by where the eyes will see them
    front_.Tick(tracked ? hands_.shown() : none);
}

}  // namespace handsin
