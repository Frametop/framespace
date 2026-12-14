// Where the viewer's head and hands are, told to the apps that asked (FT_TRACK) and have an
// immersive space open, in that space's own coordinates. No SteamVR, files or sockets: the caller
// gives it what it knows.
#pragma once

#include "../hands/frametop/handcut.h"
#include "world.h"

#include <cstdint>
#include <vector>

namespace tracking {

// How old a camera hand's picture is when it's seen (ft-handview's status has it).
constexpr int64_t kCameraHandsNs = 36'000'000;

class Tracking {
public:
    // Once a tick. `head`: the headset's pose now, or null while it isn't known. `hands`: as the
    // cameras last saw them, `sightings` the times they have; or, `drawn`, as a tracker draws them
    // by now (handsin's drawn()), which move on between sightings: told every kHeadNs then, as of now.
    // A hand that's lost is told as where it was for kHoldNs: what lies on it stays there till it's back.
    void Tick(world::World &world, const handcut::Mat *head, const std::vector<handcut::Hand> &hands, uint64_t sightings, int64_t nowNs,
              bool drawn = false);

    // How old the hands the viewer sees are, as they see them (ft_ev_tracked).
    void Late(int64_t ns) { lateNs_ = ns; }

    static constexpr int64_t kHoldNs = 400'000'000;

private:
    std::vector<handcut::Hand> Held(const std::vector<handcut::Hand> &hands, int64_t nowNs);

    struct Last {
        handcut::Hand hand;
        int64_t seenNs = INT64_MIN / 2;
    };
    Last last_[2];   // left, right
    int64_t lateNs_ = 0;
    uint64_t sightings_ = 0;
    size_t hands_ = 0, held_ = 0;
    int64_t toldNs_ = 0;
};

}  // namespace tracking
