// SteamVR's hands for the shared space (hands/steamvr/): finds the action manifest, reads both
// hands' skeletons each tick and hands them on as a frame of the feed (handsin.h). Only space.cpp,
// which has SteamVR open, uses it.
#pragma once

#include "../hands/steamvr/input.h"
#include "handsin.h"

#include <string>

namespace skeletons {

// Where the action manifest is: in $FRAMESPACE_ACTIONS, or in actions/ beside this program.
std::string Manifest();

class Skeletons {
public:
    // False, with a line on stderr, when SteamVR won't give hands (the feed's still do).
    bool Open();
    // SteamVR's hands now, or null with none read. `poses`: every device's, standing universe.
    const handsin::Frame *Read(const vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount], int64_t nowNs);
    steamhands::Input &actions() { return input_; }
    std::string Seen() const { return input_.Seen(); }

private:
    steamhands::Input input_;
    steamhands::Feed feed_;
    handsin::Frame frame_;
};

}  // namespace skeletons
