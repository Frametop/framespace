// What ft-space draws of its own under every scene (DESIGN.md, "Input"), as visionOS does: a grab
// bar under the scene's front, to move it by, and a close button to its left. Where they stand
// in the scene's own space, the boxes they're hit in, and their draws.
#pragma once

#include "world.h"

#include <vector>

namespace chrome {

enum class Part { None, Bar, Close };

// Where `part` of scene `s` is, in the scene's own space: its middle and half its size each way.
// The hit box is a little bigger than what's drawn, so a ray doesn't have to be exact.
void Box(const world::Placed &s, Part part, float centre[3], float half[3], bool hit);

// The scene's box with its bar and close button, in its own space.
void Reach(const world::Placed &s, float lo[3], float hi[3]);

// The meshes, made on the GPU when first drawn.
class Chrome {
public:
    // Every scene's bar and close button, `hover` (a scene's app and id, and its part) lit up.
    void AddDraws(world::Gpu &gpu, const std::vector<world::Placed> &scenes, uint64_t hoverApp, uint32_t hoverScene, Part hover,
                  std::vector<world::Draw> &out);
    // Its meshes freed: before the GPU goes.
    void Free(world::Gpu &gpu);

private:
    uint32_t bar_ = 0, close_ = 0, barCount_ = 0, closeCount_ = 0;
};

}  // namespace chrome
