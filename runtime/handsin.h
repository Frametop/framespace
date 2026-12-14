// The wearer's hands, from where they come to what the shared space does with them: fingertips and
// palms that touch, and pinches. They come from the open feed (the files a tracker publishes,
// hands/frametop/fh_hands.h: tighter timing, and what Frametop's tracker writes), or from SteamVR's
// hand skeletons, which any tracker gives (hands/steamvr/input.h), handed in as a frame of the same
// feed. The same for the headset (space.h) and with none (headless.h). No SteamVR calls.
#pragma once

#include "../hands/frametop/handcut.h"
#include "../hands/frametop/handhold.h"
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
    explicit HandsIn(const std::string &dir = fh::RuntimeDir(), From from = From::Auto);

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
    // The feed's hands as ft-handview draws a model of them, by this tick: moved on from when the
    // cameras saw them, the fingers carried on and each new frame's jump faded in, and a lost one held
    // (hands/frametop/handhold.h, with ft-handview's settings). What's held in a hand goes with these, so
    // it stays in the hand the wearer sees; touches and pinches still go by where the cameras saw it.
    // SteamVR's hands are another tracker's to draw: hands() for them.
    const std::vector<handcut::Hand> &drawn() const { return steamvr_ ? steady_.hands() : drawn_; }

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
    handhold::Params holdK_;
    handhold::Side hold_[2];          // left, right
    std::vector<handcut::Hand> drawn_;
};

}  // namespace handsin
