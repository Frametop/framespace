// The wearer's hands, from where they come to what the shared space does with them: fingertips and
// palms that touch, and pinches. They come from the open feed (the files a tracker publishes,
// hands/frametop/fh_hands.h: tighter timing, and what Frametop's tracker writes), or from SteamVR's
// hand skeletons, which any tracker gives (hands/steamvr/input.h), handed in as a frame of the same
// feed. The same for the headset (space.h) and with none (headless.h). No SteamVR calls.
#pragma once

#include "../hands/frametop/handcut.h"
#include "fingers.h"
#include "pinching.h"
#include "steady.h"
#include "touch.h"

#include <string>
#include <vector>

namespace handsin {

// Where the hands are taken from.
enum class From {
    Auto,      // the feed while a tracker publishes it, SteamVR's otherwise
    Feed,      // the feed only
    SteamVR,   // SteamVR's only
};
bool ParseFrom(const std::string &name, From &out);   // auto|feed|steamvr

// The hands SteamVR has this tick, as the feed's own two files (hands/steamvr/feed.h).
struct Frame {
    const void *hands = nullptr;
    size_t size = 0;
    const fh_gestures_t *gestures = nullptr;
};

class HandsIn {
public:
    // `dir`: where a tracker publishes the feed.
    explicit HandsIn(const std::string &dir = fh::RuntimeDir(), From from = From::Auto) : from_(from), feed_(dir), typing_(dir) {}

    // `head`: the headset's pose now, or null while it isn't known. `steamvr`: SteamVR's hands
    // now, or null with none read (wantsSteamVR says whether they'd be used).
    void Tick(const handcut::Mat *head, int64_t nowNs, const Frame *steamvr = nullptr);
    bool wantsSteamVR() const { return from_ == From::SteamVR || (from_ == From::Auto && !feed_.fresh()); }
    // Where the hands came from last tick: "feed", "steamvr", or "none" with no hand in sight.
    const char *source() const { return steady_.hands().empty() ? "none" : steamvr_ ? "steamvr" : "feed"; }
    bool fromFeed() const { return !steamvr_; }

    const std::vector<touch::Touch> &touches() const { return fingers_.touches(); }
    const std::vector<touch::Pinch> &pinches() const { return pinching_.pinches(); }
    // The hands as the cameras last saw them, held steady, none while none are; `sightings` counts the times they did.
    const std::vector<handcut::Hand> &hands() const { return steady_.hands(); }
    uint64_t sightings() const { return feed_.frame() + own_.frame(); }

private:
    From from_;
    handcut::Hands feed_;   // the tracker's files
    handcut::Hands own_;    // SteamVR's hands, fed in
    bool steamvr_ = false;  // own_ is the one in use
    steady::Steady steady_;
    fingers::Fingers fingers_;
    fingers::Typing typing_;
    pinching::Pinching pinching_;
    std::vector<fingers::Hand> seen_;
};

}  // namespace handsin
