// The wearer's hands, from the files ft-hands publishes to what the shared space does with them:
// fingertips and palms that touch, pinches, and the shapes that hide what's behind them. The
// same for the headset (space.h) and with none (headless.h). No SteamVR calls.
#pragma once

#include "../screens/handcut.h"
#include "fingers.h"
#include "touch.h"
#include "veil.h"

#include <string>
#include <vector>

namespace handsin {

class HandsIn {
public:
    // `dir`: where ft-hands publishes.
    explicit HandsIn(const std::string &dir = fh::RuntimeDir()) : hands_(dir), typing_(dir) {}

    // `head`: the headset's pose now, or null while it isn't known.
    void Tick(const handcut::Mat *head, int64_t nowNs, const std::vector<world::Placed> &scenes);

    const std::vector<touch::Touch> &touches() const { return fingers_.touches(); }
    const std::vector<touch::Pinch> &pinches() const { return pinches_; }
    const veil::Veil &veil() const { return veil_; }

private:
    handcut::Hands hands_;
    fingers::Fingers fingers_;
    fingers::Typing typing_;
    veil::Veil veil_;
    std::vector<touch::Pinch> pinches_;
    std::vector<fingers::Hand> seen_;
};

}  // namespace handsin
