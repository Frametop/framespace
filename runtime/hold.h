// A press held in the shared space (DESIGN.md, "Input"): what it's on, and what its app hears of
// it. A press on an app's input target is a press and its release, and a tap, or a drag's
// beginning, changes and end, in the scene's own space; one on a grab bar carries its scene; one
// let go on a close button closes the scene. Rays (input.h) and hands (touch.h) hold presses the
// same way. No SteamVR.
#pragma once

#include "glow.h"
#include "pick.h"
#include "world.h"

#include <cstdint>
#include <string>
#include <vector>

namespace hold {

enum class Kind { Nothing, Target, Move, Close };

struct Hold {
    Kind kind = Kind::Nothing;
    uint64_t app = 0;
    uint32_t scene = 0, entity = 0, source = 0, gesture = 0;
    glow::Thing thing;            // what it lights up
    math34::M entityWorld, sceneInverse;
    float start[3] = {}, last[3] = {};   // where it was pressed, and where it is, in the room
    float sceneHit[3] = {};              // where it was pressed in the scene's own space (a move keeps it under the ray)
    float dist = 0, off[3] = {};  // how far along the ray, and from there (pick::Hit's `off`)
    float from = 0;               // how far the ray's start was from the viewer (0: unknown, or it is the viewer)
    float slack = 0;              // how far the point may move and still be a tap, metres
    float scale = 1;              // the scene's size, kept while it's moved
    bool dragging = false, posed = false;
    math34::M firstDevice, device;
    std::string what;             // what it was pressed on, as Input::Describe says it
};

// Tells apps what their presses come to, and moves and closes scenes.
class Teller {
public:
    explicit Teller(world::World &w) : world_(w) {}

    // The press on `hit`, held, and its app told (Kind::Nothing on something that takes none).
    Hold Press(const pick::Hit &hit, uint32_t source, float slack, const math34::M *device = nullptr);
    // It's at `now` (in the room): a drag, past the slack; a scene carried there, turned about +y
    // to face `toward`.
    void Follow(Hold &h, const float now[3], const float toward[3]);
    // Let go: a tap or a drag's end, or over the close button it pressed, its scene closed.
    void Release(Hold &h, bool overClose);
    // What held it went (a hand out of sight, a laser off): a drag ends, and nothing is tapped.
    void Drop(Hold &h);

private:
    void Send(const Hold &h, uint32_t kind, const float now[3]);

    world::World &world_;
    uint32_t gestures_ = 0;
};

// What lights up with what was hit.
glow::Thing ThingOf(const pick::Hit &hit);

}  // namespace hold
