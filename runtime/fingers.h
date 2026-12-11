// The hands as ft-space touches with them (touch.h): a fingertip for each finger and a palm, for
// every hand the cameras see, and where each was when it was seen before, so a quick poke
// between two sightings isn't missed. A hand that's typing on a real keyboard touches nothing
// (pointer/driver/hands/typinggate.h). No SteamVR.
#pragma once

#include "touch.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace fingers {

// A hand as seen: its 21 landmarks in the room.
struct Hand {
    uint32_t id = 0;
    bool right = false;
    float p[21][3] = {};
};

class Fingers {
public:
    // The hands now. `sighting` counts the times the hands were seen: between two of them the
    // same hands are given again, and nothing has moved. `held` is the hands (left, right) typing.
    void Tick(const std::vector<Hand> &hands, uint64_t sighting, const bool held[2]);
    const std::vector<touch::Touch> &touches() const { return touches_; }

private:
    struct Tip {
        float at[3];
    };
    std::vector<touch::Touch> touches_;
    std::map<uint32_t, Tip> was_;   // by touch id
    uint64_t sighting_ = 0;
};

// The number a hand's fingertips, palm and pinch go by.
inline uint32_t HandId(uint32_t id) { return id + 1; }

// Which hands type on a real keyboard now (left, right), from the pointer helper's file. Read at most every 100 ms.
class Typing {
public:
    explicit Typing(const std::string &dir) : path_(dir + "/typing") {}
    const bool *Held(int64_t nowNs);

private:
    const std::string path_;
    bool held_[2] = {};
    int64_t readNs_ = 0;
};

}  // namespace fingers
