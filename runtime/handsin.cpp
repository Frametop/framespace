// The wearer's hands in the shared space (handsin.h).
#include "handsin.h"

#include <cstring>

namespace handsin {

bool ParseFrom(const std::string &name, From &out) {
    if (name == "auto") out = From::Auto;
    else if (name == "feed") out = From::Feed;
    else if (name == "steamvr") out = From::SteamVR;
    else return false;
    return true;
}

void HandsIn::Tick(const handcut::Mat *head, int64_t nowNs, const Frame *steamvr) {
    const bool *typing = typing_.Held(nowNs);
    bool tracked = head && from_ != From::SteamVR && feed_.Update(*head, nowNs);
    // (asked after the feed was read: a tracker that began publishing this tick is taken at once)
    steamvr_ = head && steamvr && wantsSteamVR();
    if (steamvr_) tracked = own_.Feed(steamvr->hands, steamvr->size, steamvr->gestures, *head, nowNs);
    const handcut::Hands &hands = steamvr_ ? own_ : feed_;
    const std::vector<handcut::Hand> none;
    steady_.Tick(tracked ? hands.seen() : none);
    seen_.clear();
    // as the cameras saw them: a press goes by where a finger was, not where it may be by now
    for (const handcut::Hand &h : steady_.hands()) {
        fingers::Hand hand;
        hand.id = h.id, hand.right = h.right;
        std::memcpy(hand.p, h.p, sizeof hand.p);
        seen_.push_back(hand);
    }
    pinching_.Tick(hands.pinch(0), hands.pinch(1), steady_.hands(), typing, nowNs);
    fingers_.Tick(seen_, hands.frame(), typing);
}

}  // namespace handsin
