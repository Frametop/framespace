// Pointing and touching in the shared space (input.h).
#include "input.h"
#include "reach.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace input {

using hold::Hold;
using hold::Kind;

namespace {

constexpr float kDragStart = 0.01f;         // metres the point moves before a press is a drag, not a tap...
constexpr float kDragTurn = 0.025f;         // ...and, for a ray, this much of its length (1.4 degrees): a hand turns as it presses
constexpr float kAtHand = 0.2f;             // a ray that starts this near the middle of a hand is that hand's
constexpr float kPull = 1.5f;               // how much further a carried scene comes in than the hand does (a power)...
constexpr float kPullLeast = 0.15f;         // ...if its ray starts this far from the viewer: a hand's does, the gaze's and the mouse's don't
constexpr float kNearest = 0.35f, kFarthest = 6.0f;   // metres along the ray

float Length(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// Whether what was hit is a window's. SteamVR's own dot shows where a ray is on one.
bool InWindow(const std::vector<world::Placed> &scenes, const pick::Hit &hit) {
    for (const world::Placed &s : scenes)
        if (s.app == hit.app && s.scene == hit.scene) return s.kind == FT_WINDOW;
    return false;
}

// The dot where a ray lands: as big to the eye however far, within reason.
chrome::Dot DotAt(const pick::Hit &hit, bool pressed) {
    chrome::Dot d;
    std::memcpy(d.at, hit.point, sizeof d.at);
    d.radius = std::min(std::max(hit.t * 0.004f, 0.003f), 0.012f) * (pressed ? 1.6f : 1);   // bigger while it presses
    return d;
}

// Near enough the same that drawing again would show nothing new.
bool Same(const std::vector<chrome::Dot> &a, const std::vector<chrome::Dot> &b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const float d[3] = {a[i].at[0] - b[i].at[0], a[i].at[1] - b[i].at[1], a[i].at[2] - b[i].at[2]};
        if (Length(d) > 0.001f || std::fabs(a[i].radius - b[i].radius) > 0.0005f) return false;
    }
    return true;
}

// "ID app scene entity part", or "ID none".
std::string Line(uint32_t id, bool found, const pick::Hit &hit) {
    char line[160];
    if (!found) return std::snprintf(line, sizeof line, "%u none", id), line;
    const char *part = hit.part == chrome::Part::Bar ? "bar" : hit.part == chrome::Part::Close ? "close" : hit.part == chrome::Part::Glass ? "glass" : "entity";
    std::snprintf(line, sizeof line, "%u %llu %u %u %s", id, static_cast<unsigned long long>(hit.app), hit.scene, hit.entity, part);
    return line;
}

}  // namespace

void Input::SetEye(const float eye[3]) {
    std::memcpy(eye_, eye, sizeof eye_);
    hasEye_ = true;
}

float Input::FromEye(const float at[3]) const {
    const float d[3] = {at[0] - eye_[0], at[1] - eye_[1], at[2] - eye_[2]};
    return hasEye_ ? Length(d) : 0;
}

float Input::Along(const Hold &h, const Pointer &p) const {
    const float from = FromEye(p.origin);
    if (h.kind != Kind::Move || h.from < kPullLeast || from <= 0) return h.dist;
    return std::min(std::max(h.dist * std::pow(from / h.from, kPull), std::min(kNearest, h.dist)), std::max(kFarthest, h.dist));
}

bool Input::Holding(uint32_t id) const {
    const auto h = holds_.find(id);
    return h != holds_.end() && h->second.kind != Kind::Nothing;
}

bool Input::Quiet(const Pointer &p, const std::vector<Touch> &touches) const {
    for (const Touch &t : touches) {
        if (!t.palm || !touching_.Near(t.hand)) continue;
        const float d[3] = {p.origin[0] - t.tip[0], p.origin[1] - t.tip[1], p.origin[2] - t.tip[2]};
        if (Length(d) < kAtHand) return true;
    }
    return false;
}

void Input::Tick(const std::vector<Pointer> &pointers, const std::vector<Touch> &touches, double dt, const std::vector<Pinch> &pinches) {
    const std::vector<world::Target> targets = world_.Targets();
    std::vector<world::Placed> scenes = world_.Scenes();
    std::vector<Seen> seen;
    std::map<uint32_t, bool> down;
    std::vector<glow::On> lit;
    std::vector<chrome::Dot> dots;
    touching_.Tick(touches, pinches, targets, scenes, hasEye_ ? eye_ : nullptr, dt, lit);
    scenes = world_.Scenes();   // a hand may have moved one
    for (const Pointer &p : pointers) {
        Seen s;
        s.id = p.id, s.pressed = p.pressed;
        const Seen *was = nullptr;
        for (const Seen &o : seen_)
            if (o.id == p.id && o.found) was = &o;
        // A squeeze can pick up a nearby solid without the controller
        // pointing back at its own handle. Prefer it over a distant ray hit.
        if (p.posed && p.grip && !Holding(p.id)) {
            float best = .055f;
            for (const auto &t : targets) {
                if (!t.input || !world_.DragPoses(t.app, t.scene)) continue;
                const reach::Body body(t);
                if (!body.ok() || body.flat() || !body.InScene(p.origin)) continue;
                const float gap = body.Gap(p.origin);
                if (gap >= best) continue;
                best = gap;
                s.found = true;
                s.hit.app = t.app, s.hit.scene = t.scene, s.hit.entity = t.entity;
                s.hit.input = true, s.hit.lights = t.lights, s.hit.world = t.world;
                std::memcpy(s.hit.point, p.origin, sizeof s.hit.point);
            }
        }
        if (!s.found && !p.directOnly && (Holding(p.id) || (p.posed && p.grip) || !Quiet(p, touches)))
            s.found = pick::Aim(targets, scenes, p.origin, p.dir, was ? &was->hit : nullptr, s.hit);
        // A physical grip joins a trigger only for opted-in immersive
        // objects. It must never click a window or its chrome.
        const auto held = holds_.find(p.id);
        if (p.posed && p.grip && (held != holds_.end() ? held->second.posed :
                s.found && s.hit.entity && world_.DragPoses(s.hit.app, s.hit.scene))) s.pressed = true;
        seen.push_back(s);
        down[p.id] = s.pressed;
    }
    for (size_t i = 0; i < pointers.size(); ++i) {
        const Pointer &p = pointers[i];
        Seen &s = seen[i];
        const float len = Length(p.dir);
        if (!p.directOnly && s.found && s.hit.part != chrome::Part::Glass && !InWindow(scenes, s.hit)) dots.push_back(DotAt(s.hit, s.pressed));
        auto held = holds_.find(p.id);
        if (held != holds_.end()) {
            Hold &h = held->second;
            float now[3];
            const float along = Along(h, p);
            for (int k = 0; k < 3; ++k) now[k] = p.origin[k] + (len > 1e-9f ? p.dir[k] / len : 0) * along + h.off[k];
            if (h.posed && p.posed) h.device = p.device;
            if (s.pressed) {
                teller_.Follow(h, now, p.origin);
                if (h.kind == Kind::Move) scenes = world_.Scenes();   // it moved
            } else {
                if (h.dragging) std::memcpy(h.last, now, sizeof now);   // it ends where it's let go
                teller_.Release(h, s.found && s.hit.part == chrome::Part::Close && s.hit.app == h.app && s.hit.scene == h.scene);
                holds_.erase(held);
            }
        } else if (s.pressed && !down_[p.id]) {
            Hold &h = holds_[p.id] = s.found ? teller_.Press(s.hit, p.source, std::max(kDragStart, kDragTurn * s.hit.t), p.posed ? &p.device : nullptr) : Hold();
            h.from = FromEye(p.origin);
            h.what = Line(p.id, s.found, s.hit);
        }
        // what it lights up: what it pressed, until it's let go, or else what it's on
        glow::On on;
        held = holds_.find(p.id);
        if (held != holds_.end()) {
            on.thing = held->second.thing, on.pressed = true;
            std::memcpy(on.at, held->second.last, sizeof on.at);
        } else if (s.found) {
            on.thing = hold::ThingOf(s.hit);
            std::memcpy(on.at, s.hit.point, sizeof on.at);
        }
        lit.push_back(on);
    }
    for (auto it = holds_.begin(); it != holds_.end();) {   // rays no longer given
        if (down.count(it->first)) { ++it; continue; }
        teller_.Drop(it->second);
        it = holds_.erase(it);
    }
    down_ = down;
    glow_.Tick(lit, dt);
    if (!Same(dots, dots_)) dots_ = std::move(dots), ++version_;
    seen_ = std::move(seen);
}

void Input::AddDraws(std::vector<world::Draw> &out) {
    chrome_.AddDraws(world_.gpu(), world_.Scenes(), out);
    glow_.Light(out);
    chrome_.AddDots(world_.gpu(), dots_, out);
}

std::string Input::Describe() const {
    std::string out;
    for (const Seen &s : seen_) out += Line(s.id, s.found, s.hit) + (s.pressed ? " 1\n" : " 0\n");
    return out;
}

std::string Input::Pressed() const {
    std::string out;
    for (const Seen &s : seen_) {
        const auto h = holds_.find(s.id);
        if (s.pressed && h != holds_.end()) out += (out.empty() ? "" : "; ") + h->second.what;
    }
    return out;
}

}  // namespace input
