// The wearer's hands in the shared space, as shapes that hide what's behind them (DESIGN.md,
// "Hands and depth"). ft-space's sheet and the hands ft-handview draws are flat overlays, one
// wholly over the other; while a hand is at a scene the sheet goes over the hands, with a hole
// where a hand is in front: the hand shows through it, and what's in front of the hand hides it.
#pragma once

#include "../screens/handcut.h"
#include "world.h"

#include <cstdint>
#include <vector>

namespace veil {

constexpr float kAt = 0.10f, kAway = 0.15f;   // a hand this near to a scene's box is at it, till it's this far
constexpr float kBehind = 0.3f;               // ...and this far behind it: there it's to be hidden
constexpr float kMoved = 0.001f;              // a joint that moved this much is drawn anew

// A hand's shape, as triangles in the room (nine numbers each) added to `out`.
void Shape(const handcut::Hand &hand, std::vector<float> &out);

class Veil {
public:
    // The hands where the eyes will see them (Hands::shown), and the scenes there are.
    void Tick(const std::vector<handcut::Hand> &hands, const std::vector<world::Placed> &scenes);

    bool on() const { return !triangles_.empty(); }                  // a hand is at a scene
    const std::vector<float> &triangles() const { return triangles_; }   // the hands that are
    uint64_t version() const { return version_; }                    // changes as they do

private:
    struct Drawn {
        uint32_t id;
        float p[21][3];
    };
    std::vector<Drawn> drawn_;
    std::vector<float> triangles_;
    uint64_t version_ = 0;
};

}  // namespace veil
