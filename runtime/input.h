// What framespace does with pointing and touching (DESIGN.md, "Input"): rays from controllers, the
// 3D mouse, the gaze or a hand's ray, each pressing or not, and hands (touch.h). It finds what
// each ray is on (pick.h: an app's input target, or a scene's grab bar or close button), lights
// it up (glow.h), and turns presses into what apps get (hold.h). A press on a grab bar moves its
// scene, turning it to face the pointer. Apps never see a ray.
// No SteamVR here: the live space (space.cpp) and the commands (admin.h) give it the rays.
#pragma once

#include "chrome.h"
#include "glow.h"
#include "hold.h"
#include "pick.h"
#include "touch.h"
#include "world.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace input {

// One ray, pressing or not: a controller's trigger, a pinch, a mouse button. `id` is stable for
// as long as the ray is given; `source` is the protocol's (FT_SRC_...).
struct Pointer {
    uint32_t id = 0;
    uint32_t source = FT_SRC_CONTROLLER;
    float origin[3] = {}, dir[3] = {0, 0, -1};
    bool pressed = false;
    bool posed = false, grip = false, directOnly = false;
    math34::M device;
};

using touch::Pinch;
using touch::Touch;

class Input {
public:
    explicit Input(world::World &w) : world_(w), teller_(w), touching_(teller_) {}

    // Every ray, fingertip and pinch now, `dt` seconds after the last time. A ray or hand no
    // longer given ends what it was doing (a drag ends; nothing is tapped). A hand at something
    // to touch presses with its fingers alone: a ray that starts at it does nothing new.
    void Tick(const std::vector<Pointer> &pointers, const std::vector<Touch> &touches, double dt, const std::vector<Pinch> &pinches = {});
    // Stop pinches, touches and rays before an exclusive scene takes over.
    void Suspend() {
        touching_.Cancel();
        Tick({}, {}, 0);
        hasEye_ = false;
    }
    // Where the viewer's eyes are, in the room.
    void SetEye(const float eye[3]);
    // The scenes' bars and close buttons, to draw with the apps' content (`out`), and what's
    // pointed at in all of it lit up.
    void AddDraws(std::vector<world::Draw> &out);
    // Its meshes freed: before the GPU goes.
    void Free() { chrome_.Free(world_.gpu()); }

    // Bumped when AddDraws would show something new (the world counts its own).
    uint64_t version() const { return version_ + glow_.version(); }
    // One line per ray given last: "ID app scene entity part pressed" (`none` for nothing hit).
    std::string Describe() const;
    // The lines of those pressing, on one line.
    std::string Pressed() const;

private:
    // Whether a ray from `origin` starts at a hand that's touching, or about to.
    bool Quiet(const Pointer &p, const std::vector<Touch> &touches) const;
    bool Holding(uint32_t id) const;
    // How far along its ray what's held is now: nearer as the hand that carries it comes in.
    float Along(const hold::Hold &h, const Pointer &p) const;
    float FromEye(const float at[3]) const;

    struct Seen {
        uint32_t id = 0;
        bool found = false, pressed = false;
        pick::Hit hit;
    };

    world::World &world_;
    chrome::Chrome chrome_;
    glow::Glow glow_;
    hold::Teller teller_;
    touch::Touching touching_;
    std::map<uint32_t, hold::Hold> holds_;   // by pointer id
    std::map<uint32_t, bool> down_;    // whether each pointer was pressing
    std::vector<Seen> seen_;           // what each ray met last, for Describe
    std::vector<chrome::Dot> dots_;    // where rays land on volumes and in immersive spaces
    uint64_t version_ = 0;
    float eye_[3] = {};
    bool hasEye_ = false;
};

}  // namespace input
