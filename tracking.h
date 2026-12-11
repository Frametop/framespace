// Where the viewer's head and hands are, told to the apps that asked (FT_TRACK) and have an
// immersive space open, in that space's own coordinates. No SteamVR, files or sockets: the caller
// gives it what it knows.
#pragma once

#include "../screens/handcut.h"
#include "world.h"

#include <cstdint>
#include <vector>

namespace tracking {

class Tracking {
public:
    // Once a tick. `head`: the headset's pose now, or null while it isn't known. `hands`: as the
    // cameras last saw them, `sightings` the times they have.
    void Tick(world::World &world, const handcut::Mat *head, const std::vector<handcut::Hand> &hands, uint64_t sightings, int64_t nowNs);

private:
    uint64_t sightings_ = 0;
    size_t hands_ = 0;
    int64_t toldNs_ = 0;
};

}  // namespace tracking
