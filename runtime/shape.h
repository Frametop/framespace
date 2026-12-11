// The shapes that are hit in the shared space (pick.h, reach.h), each in its target's own space: a
// box, a ball, a capsule or a mesh, and where a ray meets one. No state, and no SteamVR.
#pragma once

#include "world.h"

namespace shape {

using math34::M;

float Dot(const float a[3], const float b[3]);
float Length(const float v[3]);

struct Shape {
    enum Kind { Box, Ball, Capsule, Mesh } kind = Box;
    float c[3], h[3];   // its middle, and half its size each way
    const world::HitMesh *mesh = nullptr;
};

Shape BoxOf(const float lo[3], const float hi[3]);
Shape ShapeOf(const world::Target &tg);
// A capsule's radius, and how far its ends' middles are from its own, up and down.
float CapsuleRadius(const Shape &s, float &up);

// The stretch of the ray `o + t d` (d not unit: t is the room's metres) inside the shape's box, from 0 on.
bool InBox(const Shape &s, const float o[3], const float d[3], float &in, float &out);
// Where the ray first meets the shape between `from` and `to` along it: at `from`, when it's inside there.
bool Meets(const Shape &s, const float o[3], const float d[3], float from, float to, float &t);
// The point of the shape nearest to `p` (near enough, for a stretched ball; a mesh's box's).
void Nearest(const Shape &s, const float p[3], float out[3]);

// A ray of the room in a space of its own.
struct Ray {
    M inv;
    float o[3], d[3];
    bool ok;
    Ray(const M &world, const float origin[3], const float dir[3]) : ok(math34::Inverse(world, inv)) {
        if (ok) math34::Apply(inv, origin, o), math34::ApplyDir(inv, dir, d);
    }
};

}  // namespace shape
