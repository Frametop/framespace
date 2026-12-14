// The drawn hands stopped at the shared space's things (DESIGN.md, "Hands and depth"): where a drawn
// hand would go into one, how it's to bend instead, for whoever draws it (../hands/solids/handpose.h).
// Only its picture bends: touches, pinches and what apps hold go by the tracked hand.
//
// A hand's joints are balls of their radii, with one more halfway along each finger's bone. The palm
// is pushed out of what it's in, a little; then each finger, from its knuckle out, turns back about
// the joint it hangs from until it's clear, so a fist round a rod's grip closes on the grip and a
// fingertip on a block rests on it. What a hand is far into it went through (fast, or a tracking
// jump): it's left as it is, and so is a fast hand. Things whose triangles face out only: their
// insides are known. No GPU, SteamVR or files (tests/handcontact-test.cpp).
#pragma once

#include "../hands/frametop/handcut.h"
#include "../hands/solids/handpose.h"
#include "../hands/solids/handsolids.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace handcontact {

struct Params {
    double palmMostM = 0.02;   // the palm is pushed out at most this...
    double throughM = 0.01;    // ...and still further in than this after it, it went through
    double deepM = 0.04;       // a ball further in than this went through
    double fastMps = 2.0;      // a palm faster than this isn't bent
    double grow = 1.0;         // the balls' radii, times this (the drawn hand's fatter than the tracked one's)
    double reachM = 0.03;      // triangles this far past a hand's own reach are passed over
    size_t mostTriangles = 20000;   // looked at for one hand, at most
};

// A mesh by its number, as the things' files have it; null when it isn't known.
using MeshOf = std::function<const handsolids::Mesh *(uint32_t mesh)>;

// How each hand's to bend round `things` (kSolid ones, kClosed: their triangles face out): one a
// hand, its moves zero where it meets nothing.
std::vector<handpose::Hand> Solve(const std::vector<handcut::Hand> &hands, const std::vector<handsolids::Thing> &things, const MeshOf &meshes,
                                  const Params &k = {});

}  // namespace handcontact
