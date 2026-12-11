// What a fingertip is on (DESIGN.md, "Input"): how far it is from something that can be pressed,
// and whether the way it went since the hands were last seen pressed it. A flat thing (a window's
// button) is pressed by going in through its front; a solid one by going in from anywhere. All
// distances are the room's metres. No state, and no SteamVR.
#pragma once

#include "shape.h"
#include "world.h"

namespace reach {

constexpr float kIn = 0.004f;       // a fingertip presses this far outside: it's the middle of one that's tracked
constexpr float kEdge = 0.003f;     // ...and this far off a flat thing's edges
constexpr float kFlat = 0.006f;     // half as thick as this, or less, is flat

// A fingertip's way since the last time the hands were seen.
struct Way {
    float from[3], to[3];
    bool moved = true;              // false: there's no `from` (put there by a command), and it presses what it's in
    float points[3] = {};           // the way the finger points: it presses a flat thing only if that's into it (zero: any)
};

// Something to press, its place worked out once for every finger.
class Body {
public:
    Body() = default;
    explicit Body(const world::Target &tg);

    bool ok() const { return ok_; }
    bool flat() const { return flat_; }
    // How far outside it `p` is, and <= 0 inside.
    float Gap(const float p[3]) const;
    // Of a flat thing: how far `p` is in front of its face (behind: less than 0), and how far off
    // its edges (inside them: less than 0).
    float Height(const float p[3]) const;
    float Side(const float p[3]) const;
    // `p` put on its face, if it's flat.
    void Onto(const float p[3], float out[3]) const;
    // Whether `p` is inside its scene's bounds.
    bool InScene(const float p[3]) const;
    // The way its face looks, in the room.
    const float *face() const { return face_; }
    // Whether a finger pointing `points` points into its face.
    bool Into(const float points[3]) const;
    // A flat thing that doesn't face its scene's front can be pressed from both sides: this is
    // the side `p` is on, from now on.
    void Choose(const float p[3]);
    // Whether `way` pressed it, and how far along (0 to 1).
    bool Pressed(const Way &way, float &along) const;

private:
    bool ok_ = false, flat_ = false, either_ = false;
    int thin_ = 2;                  // the axis a flat one is thin along
    shape::Shape shape_;
    std::shared_ptr<const world::HitMesh> mesh_;
    math34::M inv_, sceneInv_;      // the room -> its own space, and its scene's
    float scale_[3] = {1, 1, 1}, face_[3] = {0, 0, 1};
    float clipLo_[3] = {}, clipHi_[3] = {};
    float sign_ = 1;                // which way along `thin_` its front is
};

}  // namespace reach
