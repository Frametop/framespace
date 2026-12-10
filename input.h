// What ft-space does with pointing and touching (DESIGN.md, "Input"): rays from controllers, the
// 3D mouse, the gaze or a hand's ray, each pressing or not, and fingertips. It finds what each
// ray meets first (an app's input target, or a scene's grab bar or close button), lights up what
// the first ray is on, and turns presses into what apps get: a tap, or a drag's beginning,
// changes and end, in the scene's own space. A press on a grab bar moves its scene, turning it
// to face the pointer; a press let go on a close button closes the scene. Apps never see a ray.
// No SteamVR here: the live space (space.cpp) and the commands (admin.h) give it the rays.
#pragma once

#include "chrome.h"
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

// What a ray met first.
struct Hit {
    uint64_t app = 0;
    uint32_t scene = 0, entity = 0;   // entity 0: a scene's own part
    chrome::Part part = chrome::Part::None;
    bool input = false, hover = false;
    float t = 0;                      // how far along the ray, metres
    float point[3] = {};              // where, in the room
    math34::M world;                  // the entity's space -> the room
};

// The nearest of `targets` and the scenes' bars and close buttons along the ray from `origin`
// along `dir` (made unit here). False when it meets nothing.
bool Cast(const std::vector<world::Target> &targets, const std::vector<world::Placed> &scenes, const float origin[3], const float dir[3], Hit &out);

class Input {
public:
    explicit Input(world::World &w) : world_(w) {}

    // Every ray and fingertip now. A ray or fingertip no longer given ends what it was doing (a
    // drag ends; nothing is tapped).
    void Tick(const std::vector<Pointer> &pointers, const std::vector<Touch> &touches);
    // The scenes' bars and close buttons, to draw with the apps' content.
    void AddDraws(std::vector<world::Draw> &out);
    // Its meshes freed: before the GPU goes.
    void Free() { chrome_.Free(world_.gpu()); }

    // Bumped when what's lit up of ft-space's own parts changes (the world counts its own).
    uint64_t version() const { return version_; }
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
        math34::M entityWorld, sceneInverse;
        float start[3] = {}, last[3] = {};   // where it was pressed, and where it is, in the room
        float sceneHit[3] = {};              // where it was pressed in the scene's own space (a move keeps it under the ray)
        float centre[3] = {}, half[3] = {};  // a fingertip's target's box, its own space
        float dist = 0;               // how far along the ray
        float slack = 0;              // how far the point may move and still be a tap, metres
        float scale = 1;              // the scene's size, kept while it's moved
        bool dragging = false;
        std::string what;             // what it was pressed on, as Describe says it
    };

    Hold Press(const Hit &hit, bool found, uint32_t source);
    void Follow(Hold &h, const float now[3], const float origin[3]);
    void Release(Hold &h, bool overClose);
    void Send(const Hold &h, uint32_t kind, const float now[3]);

    struct Seen {
        uint32_t id = 0;
        bool found = false, pressed = false;
        Hit hit;
    };

    world::World &world_;
    chrome::Chrome chrome_;
    std::map<uint32_t, Hold> holds_;   // by pointer id, and by fingertip id | kTouch
    std::map<uint32_t, bool> down_;    // whether each pointer was pressing
    std::vector<Seen> seen_;           // what each ray met last, for Describe
    std::vector<chrome::Dot> dots_;    // where rays land on volumes and in immersive spaces
    uint64_t hoverApp_ = 0, version_ = 0;
    uint32_t hoverScene_ = 0, gestures_ = 0;
    chrome::Part hoverPart_ = chrome::Part::None;
};

}  // namespace input
