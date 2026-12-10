// What a ray or a fingertip is on (DESIGN.md, "Input"): the nearest of the apps' input targets
// and the scenes' grab bars and close buttons, each hit as its own shape (a box, a ball, a
// capsule or a mesh), and, for a ray that just misses one, a little help onto it. No state, and
// no SteamVR.
#pragma once

#include "chrome.h"
#include "world.h"

#include <vector>

namespace pick {

// What a ray met first.
struct Hit {
    uint64_t app = 0;
    uint32_t scene = 0, entity = 0;   // entity 0: a scene's own part
    chrome::Part part = chrome::Part::None;
    bool input = false;
    uint32_t lights = 0;              // the entity that lights up with it (world::Target), 0 for none
    float t = 0;                      // how far along the ray, metres
    float point[3] = {};              // where, in the room
    float off[3] = {};                // from the ray to `point`: 0 unless it was helped there
    math34::M world;                  // the entity's space -> the room

    // Something that takes a press and shows it: what a ray is helped onto.
    bool button() const { return input && (lights || part == chrome::Part::Bar || part == chrome::Part::Close); }
    bool Same(const Hit &o) const { return app == o.app && scene == o.scene && entity == o.entity && part == o.part; }
};

// The nearest of `targets` and the scenes' bars, close buttons and glass along the ray from
// `origin` along `dir` (made unit here). False when it meets nothing.
bool Cast(const std::vector<world::Target> &targets, const std::vector<world::Placed> &scenes, const float origin[3], const float dir[3], Hit &out);

// Cast, and when that isn't a button, the button nearest to the ray within a degree or so of it
// (kHelp), unless something stands in front of it. `kept` is what the ray was on last (null: nothing):
// it's let go of a little later, so a hand's shake doesn't flick between two.
bool Aim(const std::vector<world::Target> &targets, const std::vector<world::Placed> &scenes, const float origin[3], const float dir[3],
         const Hit *kept, Hit &out);

// How far a fingertip (in the room) is outside a target, in the target's units; <= 0 inside.
float Outside(const world::Target &tg, const float tip[3]);
// Whether it's inside the target's scene's bounds.
bool InScene(const world::Target &tg, const float tip[3]);

}  // namespace pick
