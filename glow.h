// What's pointed at and pressed, shown (DESIGN.md, "Input"): it lights up round where the ray
// is and grows a little, and dips and lights up more while it's pressed, all eased. Under a
// fingertip it rises to meet it and sinks as it's pushed. An app's entities with a hover effect,
// and the scenes' grab bars and close buttons.
#pragma once

#include "chrome.h"
#include "world.h"

#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

namespace glow {

// What lights up as one: world::Draw's app, scene, lights and part.
struct Thing {
    uint64_t app = 0;
    uint32_t scene = 0, lights = 0, part = 0;
    explicit operator bool() const { return lights || part; }
    bool operator<(const Thing &o) const { return std::tie(app, scene, lights, part) < std::tie(o.app, o.scene, o.lights, o.part); }
};

// A ray on one, or that pressed one.
struct On {
    Thing thing;
    float at[3] = {};   // where, in the room
    bool pressed = false;
    float raise = 0, out[3] = {};   // how far it stands out to a fingertip, metres, and which way (unit)
};

class Glow {
public:
    // Everything rays are on, `dt` seconds after the last time.
    void Tick(const std::vector<On> &on, double dt);
    // What's lit up shown in `draws`.
    void Light(std::vector<world::Draw> &draws) const;
    // Bumped when Light would show something new.
    uint64_t version() const { return version_; }

private:
    struct Level {
        float hover = 0, press = 0, at[3] = {}, raise = 0, out[3] = {};
    };
    std::map<Thing, Level> levels_;
    uint64_t version_ = 0;
};

}  // namespace glow
