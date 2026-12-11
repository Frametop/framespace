// The wearer's hands, from the files ft-hands publishes to what the shared space does with them:
// fingertips and palms that touch, pinches, and the shapes that what's in front of a hand is
// cut to. The same for the headset (space.h) and with none (headless.h). No SteamVR calls.
#pragma once

#include "../screens/handcut.h"
#include "fingers.h"
#include "front.h"
#include "pinching.h"
#include "steady.h"
#include "touch.h"

#include <string>
#include <vector>

namespace handsin {

class HandsIn {
public:
    // `dir`: where ft-hands publishes.
    explicit HandsIn(const std::string &dir = fh::RuntimeDir()) : hands_(dir), typing_(dir) {}

    // `head`: the headset's pose now, or null while it isn't known.
    void Tick(const handcut::Mat *head, int64_t nowNs);

    const std::vector<touch::Touch> &touches() const { return fingers_.touches(); }
    const std::vector<touch::Pinch> &pinches() const { return pinching_.pinches(); }
    const front::Hands &front() const { return front_; }
    // The hands as the cameras last saw them, held steady, none while none are; `sightings` counts the times they did.
    const std::vector<handcut::Hand> &hands() const { return steady_.hands(); }
    uint64_t sightings() const { return hands_.frame(); }

private:
    handcut::Hands hands_;
    steady::Steady steady_;
    fingers::Fingers fingers_;
    fingers::Typing typing_;
    pinching::Pinching pinching_;
    front::Hands front_;
    std::vector<fingers::Hand> seen_;
};

}  // namespace handsin
