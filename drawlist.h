// What an eye's picture is drawn from, and in what order (meshgpu.h): the parts of the things it
// can see, solid ones first and the nearest of them first, so the GPU skips what they hide; then
// what's see-through, farthest first. No GPU calls (tests/drawlist-test.cpp).
#pragma once

#include "../avatar/view/viewmath.h"
#include "world.h"

#include <cstddef>
#include <vector>

namespace drawlist {

struct Item {
    const world::Draw *draw;
    size_t part;
    bool blend;   // see-through
    bool cut;     // some of it may lie outside its scene, or its picture cuts holes in it: each pixel is asked
    float scene, away;   // how far its scene is (see-through), and how far it is
};

// `clip`: the room -> the eye's picture; `eye`: where the eye is. The items point into `draws`.
std::vector<Item> For(const std::vector<world::Draw> &draws, const viewmath::Mat4 &clip, const float eye[3]);

}  // namespace drawlist
