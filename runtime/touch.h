// Hands touching the shared space (DESIGN.md, "Input"): fingertips and palms press what they go
// into, as many at once as there are, and a pinch right at something picks it up (a scene's grab
// bar, or an app's target). What's about to be touched lights up, and a window's buttons rise to
// the finger and sink under it. A hand this near to anything does nothing else: its laser is off
// (Input::Tick). No SteamVR.
#pragma once

#include "hold.h"
#include "reach.h"

#include <cstdint>
#include <map>
#include <vector>

namespace touch {

// One fingertip, or a palm, in the room.
struct Touch {
    uint32_t id = 0;
    float tip[3] = {};
    float from[3] = {};             // where it was when its hand was seen before this...
    bool moved = false;             // ...if it was; else it presses what it's in (a command's)
    float points[3] = {};           // the way the finger points, or the palm faces (zero: not known)
    uint32_t hand = 0;              // the hand it's one of (0: none)
    bool palm = false;              // it presses only while none of its hand's fingertips does
};

// A hand's thumb and index tips, together or not.
struct Pinch {
    uint32_t hand = 0;
    float at[3] = {};
    bool down = false;
};

class Touching {
public:
    explicit Touching(hold::Teller &t) : teller_(t) {}

    // Every fingertip, palm and pinch now, `dt` seconds after the last time. `eye` is the
    // viewer's (null: not known): a scene carried by hand turns to face it. What they light up
    // is added to `lit`.
    void Tick(const std::vector<Touch> &touches, const std::vector<Pinch> &pinches, const std::vector<world::Target> &targets,
              const std::vector<world::Placed> &scenes, const float *eye, double dt, std::vector<glow::On> &lit);
    // Release every hold immediately, bypassing the tracking loss grace period.
    void Cancel();
    // Whether that hand is at something: near enough to touch it.
    bool Near(uint32_t hand) const;

private:
    // Something to touch: a target, or a scene's own part.
    struct Goal {
        pick::Hit hit;
        reach::Body body;
    };
    struct Held {
        hold::Hold h;
        reach::Body body;
        uint32_t hand = 0;
        bool palm = false;
        double gone = 0;            // seconds since it was last seen
        bool seen = false;
    };

    static std::vector<Goal> Goals(const std::vector<world::Target> &targets, const std::vector<world::Placed> &scenes);
    void Near(const std::vector<Touch> &touches, const std::vector<Goal> &goals);
    void Pinches(const std::vector<Pinch> &pinches, const std::vector<Goal> &goals, const float *eye);
    void Tip(const Touch &t, const std::vector<Goal> &goals, std::vector<glow::On> &lit);
    void Press(uint32_t key, const Goal &g, const float at[3], uint32_t hand);
    bool Taken(const pick::Hit &hit) const;
    void DropHand(uint32_t hand);

    hold::Teller &teller_;
    std::map<uint32_t, Held> tips_;     // by touch id
    std::map<uint32_t, Held> pinched_;  // by hand: holding what it pinched
    std::map<uint32_t, bool> down_;     // whether each hand was pinching
    std::map<uint32_t, bool> near_;     // each hand's
};

}  // namespace touch
