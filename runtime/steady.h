// The wearer's hands held steady, for what the shared space does with them: touches, pinches,
// and what its apps are told. The cameras see a still fingertip wander by a couple of
// millimetres, and now and then put one centimetres off for a picture. Each joint goes through
// a One Euro filter, which takes the wander out of a still hand and lets go of a moving one; a
// joint that jumps stays where it was until it's seen there twice. Tuned on a recording of a
// person at the Blocks sample (2026-12-10, Frametop's own hand tracking): a fingertip at rest
// wanders 0.75 mm rms rather than 2.26, and a fast hand's is 4.5 mm behind. No SteamVR
// (tests/hands-test.cpp).
#pragma once

#include "../hands/frametop/handcut.h"

#include <cstdint>
#include <vector>

namespace steady {

constexpr double kCutoff = 1.0;      // Hz a still joint's motion is kept up to...
constexpr double kOpen = 60;         // ...and this many more for each metre a second it moves...
constexpr double kStill = 0.04;      // ...past this: the wander's own speed
constexpr double kSpeedCutoff = 1.0; // Hz its speed is followed at
constexpr double kJump = 0.035;      // metres a joint may be from where it was going, in one sighting
constexpr double kLost = 0.3;        // seconds unseen, and a hand starts over

// One joint. `x` a place, `t` seconds.
class Point {
public:
    // Seen at `x`, `dt` seconds after the last time: how far it goes to it, 0 to 1 (0: it
    // jumped, and isn't believed yet).
    double See(const float x[3], double dt);
    void Start(const float x[3]);   // there, at rest
    const double *at() const { return at_; }
    bool snapped() const { return snapped_; }   // See took a jump

private:
    double at_[3] = {}, raw_[3] = {};    // held steady, and as last seen
    double speed_[3] = {}, way_[3] = {}; // its velocity, followed slowly and quickly
    double other_[3] = {};               // where it seems to have jumped
    bool doubt_ = false, snapped_ = false;
    double since_ = 0;                   // seconds since it was last believed
};

class Steady {
public:
    // The hands as the cameras last saw them (handcut::Hands::seen). One a side: the id given
    // out is the side's, 0 left and 1 right.
    void Tick(const std::vector<handcut::Hand> &seen);
    const std::vector<handcut::Hand> &hands() const { return hands_; }

private:
    struct Side {
        bool known = false;
        uint32_t id = 0;          // the tracking's
        int64_t ns = 0;
        Point joint[21], elbow;
        float q[21][4] = {};
        double palm[3] = {}, v[3] = {};
    };
    static void See(Side &s, handcut::Hand &h);

    Side side_[2];
    std::vector<handcut::Hand> hands_;
};

}  // namespace steady
