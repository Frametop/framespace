// Yield to an exclusive SteamVR scene. Poll as well as handling events so
// a missed event, startup during a game or a game crash cannot strand apps.
#pragma once
#include "../lib/steamvr/vrscene.h"
#include <cstdint>

namespace space {
class Exclusive {
public:
    bool paused() const { return paused_; }
    bool due(int64_t now) const { return now >= check_; }
    void Changed() { check_ = 0; }
    void Observe(int64_t now, ftscene::Kind scene, bool remoteGame) {
        check_ = now + 100'000'000;
        if (ftscene::GivesWay(scene,remoteGame)) {
            paused_ = true;
            clearSince_ = -1;
        } else if (paused_) {
            // Do not flash the room between two scene owners.
            if (clearSince_ < 0) clearSince_ = now;
            if (now - clearSince_ >= 500'000'000) paused_ = false;
        }
    }
private:
    int64_t check_ = 0, clearSince_ = -1;
    bool paused_ = false;
};
} // namespace space
