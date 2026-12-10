// What ft-space draws of its own for every scene (DESIGN.md, "Input" and "Windows"), as visionOS
// does: a grab bar under the scene's front, to move it by, a close button to its left, and behind
// a window, its glass. Where they stand in the scene's own space, the boxes they're hit in, and
// their draws.
#pragma once

#include "world.h"

#include <map>
#include <utility>
#include <vector>

namespace chrome {

// Glass is only a window's, and takes nothing: a ray on it stops there, as on an app's content.
enum class Part { None, Bar, Close, Glass };

// Where `part` of scene `s` is, in the scene's own space: its middle and half its size each way.
// The hit box is a little bigger than what's drawn, so a ray doesn't have to be exact.
void Box(const world::Placed &s, Part part, float centre[3], float half[3], bool hit);

// Where a ray lands, drawn as a small ball there: in a volume or an immersive space SteamVR's own
// dot is at the overlay's depth, not the content's.
struct Dot {
    float at[3];   // in the room
    float radius;
};

// The scene's box with its bar and close button, in its own space.
void Reach(const world::Placed &s, float lo[3], float hi[3]);

// The meshes, made on the GPU when first drawn.
class Chrome {
public:
    // Every scene's bar and close button, and every window's glass, `hover` (a scene's app and
    // id, and its part) lit up.
    void AddDraws(world::Gpu &gpu, const std::vector<world::Placed> &scenes, uint64_t hoverApp, uint32_t hoverScene, Part hover,
                  std::vector<world::Draw> &out);
    void AddDots(world::Gpu &gpu, const std::vector<Dot> &dots, std::vector<world::Draw> &out);
    // Its meshes freed: before the GPU goes.
    void Free(world::Gpu &gpu);

private:
    struct Mesh {
        uint32_t handle = 0, count = 0;
        bool used = false;   // drawn this time: the others are freed
    };
    const Mesh &Glass(world::Gpu &gpu, float w, float h);

    uint32_t bar_ = 0, close_ = 0, barCount_ = 0, closeCount_ = 0;   // (the close button's ball is the dots' too)
    std::map<std::pair<int, int>, Mesh> glass_;   // by size, in millimetres: its corners stay round whatever the size; only the sizes open
};

}  // namespace chrome
