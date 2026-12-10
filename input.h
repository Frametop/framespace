// What ft-space does with pointing and touching (DESIGN.md, "Input"): rays from controllers, the
// 3D mouse, the gaze or a hand's ray, each pressing or not, and fingertips. It finds what each
// is on (pick.h: an app's input target, or a scene's grab bar or close button), lights it up
// (glow.h), and turns presses into what apps get: a press and its release, and a tap, or a
// drag's beginning, changes and end, in the scene's own space. A press on a grab bar moves its scene, turning it
// to face the pointer; a press let go on a close button closes the scene. Apps never see a ray.
// No SteamVR here: the live space (space.cpp) and the commands (admin.h) give it the rays.
#pragma once

#include "chrome.h"
#include "glow.h"
#include "pick.h"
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
};

// An index fingertip in the room: touching an input target taps it, moving while touching drags.
struct Touch {
    uint32_t id = 0;
    float tip[3] = {};
};

class Input {
public:
    explicit Input(world::World &w) : world_(w) {}

    // Every ray and fingertip now, `dt` seconds after the last time. A ray or fingertip no longer
    // given ends what it was doing (a drag ends; nothing is tapped).
    void Tick(const std::vector<Pointer> &pointers, const std::vector<Touch> &touches, double dt);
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
    enum class Kind { Nothing, Target, Move, Close };
    struct Hold {
        Kind kind = Kind::Nothing;
        uint64_t app = 0;
        uint32_t scene = 0, entity = 0, source = 0, gesture = 0;
        glow::Thing thing;            // what it lights up
        math34::M entityWorld, sceneInverse;
        float start[3] = {}, last[3] = {};   // where it was pressed, and where it is, in the room
        float sceneHit[3] = {};              // where it was pressed in the scene's own space (a move keeps it under the ray)
        world::Target target;         // a fingertip's
        float dist = 0, off[3] = {};  // how far along the ray, and from there (pick::Hit's `off`)
        float slack = 0;              // how far the point may move and still be a tap, metres
        float scale = 1;              // the scene's size, kept while it's moved
        bool dragging = false;
        std::string what;             // what it was pressed on, as Describe says it
    };

    Hold Press(const pick::Hit &hit, bool found, uint32_t source);
    void Begin(Hold &h);   // a press on a target, its app told
    void Follow(Hold &h, const float now[3], const float origin[3]);
    void Release(Hold &h, bool overClose);
    void Send(const Hold &h, uint32_t kind, const float now[3]);

    struct Seen {
        uint32_t id = 0;
        bool found = false, pressed = false;
        pick::Hit hit;
    };

    world::World &world_;
    chrome::Chrome chrome_;
    glow::Glow glow_;
    std::map<uint32_t, Hold> holds_;   // by pointer id, and by fingertip id | kTouch
    std::map<uint32_t, bool> down_;    // whether each pointer was pressing
    std::vector<Seen> seen_;           // what each ray met last, for Describe
    std::vector<chrome::Dot> dots_;    // where rays land on volumes and in immersive spaces
    uint64_t version_ = 0;
    uint32_t gestures_ = 0;
};

}  // namespace input
