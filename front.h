// What of the shared space goes over the wearer's hands (DESIGN.md, "Hands and depth"). The
// hands ft-handview draws are over everything, as they are over the displays; ft-space draws
// what stands between them and the eyes once more, on an overlay of its own over the hands. This
// works out which things those may be, and the hands' shapes that cut them to just what's nearer
// than the hand (meshgpu.h, Renderer::Front). No SteamVR or GPU (tests/hands-test.cpp).
#pragma once

#include "../screens/handcut.h"
#include "world.h"

#include <cstdint>
#include <vector>

namespace front {

constexpr float kWider = 0.008f;    // how much wider than a hand its shape is: no rim of the drawn hand shows round what's over it
constexpr float kNearer = 0.015f;   // metres nearer the eyes than a hand something must be to go over it: its depth is known no better
constexpr float kMoved = 0.001f;    // a joint that moved this much makes a hand's shape anew

// A hand's shape, as triangles in the room (nine numbers each) added to `out`.
void Shape(const handcut::Hand &hand, std::vector<float> &out);

// Of `draws`, the things that may stand between one of `hands` and one of the `eyes`.
std::vector<world::Draw> Before(const std::vector<handcut::Hand> &hands, const std::vector<world::Draw> &draws, const float eyes[2][3]);

// The hands' shapes, as they move.
class Hands {
public:
    // The hands where the eyes will see them (handcut::Hands::shown).
    void Tick(const std::vector<handcut::Hand> &hands);

    const std::vector<handcut::Hand> &hands() const { return hands_; }
    const std::vector<float> &triangles() const { return triangles_; }
    uint64_t version() const { return version_; }   // changes as they do

private:
    std::vector<handcut::Hand> hands_;   // as last shaped
    std::vector<float> triangles_;
    uint64_t version_ = 0;
};

}  // namespace front
