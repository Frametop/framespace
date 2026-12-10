// Pointing and touching in the shared space (input.h).
#include "input.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace input {

namespace {

constexpr uint32_t kTouch = 0x80000000u;   // fingertips' holds, apart from the rays'
constexpr float kDragStart = 0.01f;         // metres the point moves before a press is a drag, not a tap...
constexpr float kDragTurn = 0.025f;         // ...and, for a ray, this much of its length (1.4 degrees): a hand turns as it presses
constexpr float kTouchIn = 0.004f;          // a fingertip this far into a box's margin touches it...
constexpr float kTouchOut = 0.02f;          // ...and lets go this far out

using math34::M;

float Length(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// Where the ray `o + t d` (d in the box's space, not made unit, so t stays the room's) enters the
// box, t >= 0, and where it leaves. False when it misses.
bool Slab(const float o[3], const float d[3], const float c[3], const float h[3], float &t, float &out) {
    double near = 0, far = 1e30;
    for (int k = 0; k < 3; ++k) {
        const double lo = c[k] - h[k], hi = c[k] + h[k];
        if (std::fabs(d[k]) < 1e-12) {
            if (o[k] < lo || o[k] > hi) return false;
            continue;
        }
        double a = (lo - o[k]) / d[k], b = (hi - o[k]) / d[k];
        if (a > b) std::swap(a, b);
        near = std::max(near, a), far = std::min(far, b);
        if (near > far) return false;
    }
    t = float(near), out = float(far);
    return true;
}

// The ray against a box in `world`'s space; t (in) and out in the room's metres along the unit `dir`.
bool RayBox(const M &world, const float c[3], const float h[3], const float origin[3], const float dir[3], float &t, float &out) {
    M inv;
    if (!math34::Inverse(world, inv)) return false;
    float o[3], d[3];
    math34::Apply(inv, origin, o);
    math34::ApplyDir(inv, dir, d);
    return Slab(o, d, c, h, t, out);
}

bool RayBox(const M &world, const float c[3], const float h[3], const float origin[3], const float dir[3], float &t) {
    float out;
    return RayBox(world, c, h, origin, dir, t, out);
}

// A target's scene's Bounds as a centre and half sizes.
void ClipBox(const world::Target &tg, float c[3], float h[3]) {
    for (int k = 0; k < 3; ++k) c[k] = (tg.clipLo[k] + tg.clipHi[k]) / 2, h[k] = (tg.clipHi[k] - tg.clipLo[k]) / 2;
}

// Where the ray meets the part of a target inside its scene's Bounds: what sticks out of its
// scene can't take a press meant for something else.
bool RayTarget(const world::Target &tg, const float origin[3], const float dir[3], float &t) {
    float in, out, sceneIn, sceneOut, c[3], h[3];
    if (!RayBox(tg.world, tg.centre, tg.half, origin, dir, in, out)) return false;
    ClipBox(tg, c, h);
    if (!RayBox(tg.scenePose, c, h, origin, dir, sceneIn, sceneOut)) return false;
    t = std::max(in, sceneIn);
    return t <= std::min(out, sceneOut);
}

// How far `p` (in the room) is outside the box in `world`'s space, in the box's units; <= 0 inside.
float Outside(const M &world, const float c[3], const float h[3], const float p[3]) {
    M inv;
    if (!math34::Inverse(world, inv)) return 1e30f;
    float q[3];
    math34::Apply(inv, p, q);
    float worst = -1e30f;
    for (int k = 0; k < 3; ++k) worst = std::max(worst, std::fabs(q[k] - c[k]) - h[k]);
    return worst;
}

M SceneInverse(const world::World &w, uint64_t app, uint32_t scene) {
    M inv;
    for (const world::Placed &p : w.Scenes())
        if (p.app == app && p.scene == scene) math34::Inverse(p.pose, inv);
    return inv;
}

// Whether what was hit is a window's. SteamVR's own dot shows where a ray is on one.
bool InWindow(const std::vector<world::Placed> &scenes, const Hit &hit) {
    for (const world::Placed &s : scenes)
        if (s.app == hit.app && s.scene == hit.scene) return s.kind == FT_WINDOW;
    return false;
}

// The dot where a ray lands: as big to the eye however far, within reason.
chrome::Dot DotAt(const Hit &hit) {
    chrome::Dot d;
    std::memcpy(d.at, hit.point, sizeof d.at);
    d.radius = std::min(std::max(hit.t * 0.004f, 0.003f), 0.012f);
    return d;
}

// Near enough the same that drawing again would show nothing new.
bool Same(const std::vector<chrome::Dot> &a, const std::vector<chrome::Dot> &b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const float d[3] = {a[i].at[0] - b[i].at[0], a[i].at[1] - b[i].at[1], a[i].at[2] - b[i].at[2]};
        if (Length(d) > 0.001f) return false;
    }
    return true;
}

}  // namespace

bool Cast(const std::vector<world::Target> &targets, const std::vector<world::Placed> &scenes, const float origin[3], const float dir[3], Hit &out) {
    const float len = Length(dir);
    if (!(len > 1e-9f) || !std::isfinite(len)) return false;
    const float d[3] = {dir[0] / len, dir[1] / len, dir[2] / len};
    bool found = false;
    float t = 0;
    for (const world::Target &tg : targets) {
        if (RayTarget(tg, origin, d, t) && (!found || t < out.t)) {
            found = true;
            out = Hit();
            out.app = tg.app, out.scene = tg.scene, out.entity = tg.entity, out.input = tg.input, out.hover = tg.hover, out.t = t, out.world = tg.world;
        }
    }
    for (const world::Placed &s : scenes) {
        if (s.kind == FT_IMMERSIVE) continue;
        for (chrome::Part part : {chrome::Part::Bar, chrome::Part::Close, chrome::Part::Glass}) {
            if (part == chrome::Part::Glass && s.kind != FT_WINDOW) continue;
            float c[3], h[3];
            chrome::Box(s, part, c, h, part != chrome::Part::Glass);
            if (RayBox(s.pose, c, h, origin, d, t) && (!found || t < out.t)) {
                found = true;
                out = Hit();
                out.app = s.app, out.scene = s.scene, out.part = part, out.t = t, out.world = s.pose;
                out.input = out.hover = part != chrome::Part::Glass;   // glass only stops the ray
            }
        }
    }
    if (found)
        for (int k = 0; k < 3; ++k) out.point[k] = origin[k] + d[k] * out.t;
    return found;
}

namespace {

// "ID app scene entity part", or "ID none".
std::string Line(uint32_t id, bool found, const Hit &hit) {
    char line[160];
    if (!found) return std::snprintf(line, sizeof line, "%u none", id), line;
    const char *part = hit.part == chrome::Part::Bar ? "bar" : hit.part == chrome::Part::Close ? "close" : hit.part == chrome::Part::Glass ? "glass" : "entity";
    std::snprintf(line, sizeof line, "%u %llu %u %u %s", id, static_cast<unsigned long long>(hit.app), hit.scene, hit.entity, part);
    return line;
}

}  // namespace

Input::Hold Input::Press(const Hit &hit, bool found, uint32_t source) {
    Hold h;
    if (!found || !hit.input) return h;   // nothing, or something that only blocks: the press goes nowhere
    h.app = hit.app, h.scene = hit.scene, h.entity = hit.entity, h.source = source, h.dist = hit.t;
    h.slack = std::max(kDragStart, kDragTurn * hit.t);
    h.entityWorld = hit.world, h.sceneInverse = SceneInverse(world_, hit.app, hit.scene);
    std::memcpy(h.start, hit.point, sizeof h.start), std::memcpy(h.last, hit.point, sizeof h.last);
    math34::Apply(h.sceneInverse, hit.point, h.sceneHit);
    for (const world::Placed &p : world_.Scenes())
        if (p.app == hit.app && p.scene == hit.scene) h.scale = std::hypot(p.pose.m[0], p.pose.m[4], p.pose.m[8]);
    h.kind = hit.part == chrome::Part::Bar ? Kind::Move : hit.part == chrome::Part::Close ? Kind::Close : Kind::Target;
    h.gesture = ++gestures_;
    return h;
}

void Input::Send(const Hold &h, uint32_t kind, const float now[3]) {
    ft_ev_event ev{};
    ev.scene = h.scene, ev.entity = h.entity, ev.kind = kind, ev.source = h.source, ev.gesture = h.gesture;
    M toEntity;
    math34::Inverse(h.entityWorld, toEntity);
    math34::Apply(toEntity, now, ev.local);
    math34::Apply(h.sceneInverse, now, ev.point);
    const float moved[3] = {now[0] - h.start[0], now[1] - h.start[1], now[2] - h.start[2]};
    math34::ApplyDir(h.sceneInverse, moved, ev.translation);
    world_.Event(h.app, ev);
}

void Input::Follow(Hold &h, const float now[3], const float origin[3]) {
    std::memcpy(h.last, now, sizeof h.last);
    if (h.kind == Kind::Target) {
        const float moved[3] = {now[0] - h.start[0], now[1] - h.start[1], now[2] - h.start[2]};
        // a drag begins where it was pressed, however far that is by the time it's a drag
        if (!h.dragging && Length(moved) > h.slack) h.dragging = true, Send(h, FT_DRAG_BEGIN, h.start);
        if (h.dragging) Send(h, FT_DRAG_CHANGE, now);
    } else if (h.kind == Kind::Move && origin) {
        // the point pressed stays under the ray, at the distance it was pressed at; the scene turns
        // about +y to face where the ray comes from
        const double yaw = std::atan2(double(origin[0]) - now[0], double(origin[2]) - now[2]);
        M pose = math34::YawAt(yaw, h.scale, 0, 0, 0);
        float turned[3];
        math34::ApplyDir(pose, h.sceneHit, turned);
        for (int k = 0; k < 3; ++k) pose.m[k * 4 + 3] = now[k] - turned[k];
        world_.Move(h.app, h.scene, pose);
    }
}

void Input::Release(Hold &h, bool overClose) {
    if (h.kind == Kind::Target) {
        if (h.dragging) Send(h, FT_DRAG_END, h.last);
        else Send(h, FT_TAP, h.start);
    } else if (h.kind == Kind::Close && overClose) {
        world_.Close(h.app, h.scene);
    }
}

void Input::Tick(const std::vector<Pointer> &pointers, const std::vector<Touch> &touches) {
    const std::vector<world::Target> targets = world_.Targets();
    std::vector<world::Placed> scenes = world_.Scenes();
    std::vector<Seen> seen;
    std::map<uint32_t, bool> down;
    const Hit *lit = nullptr;
    bool litFound = false;
    std::vector<chrome::Dot> dots;
    for (const Pointer &p : pointers) {
        Seen s;
        s.id = p.id, s.pressed = p.pressed;
        s.found = Cast(targets, scenes, p.origin, p.dir, s.hit);
        seen.push_back(s);
        down[p.id] = p.pressed;
    }
    for (size_t i = 0; i < pointers.size(); ++i) {
        const Pointer &p = pointers[i];
        Seen &s = seen[i];
        const float len = Length(p.dir);
        if (s.found && s.hit.part != chrome::Part::Glass && !InWindow(scenes, s.hit)) dots.push_back(DotAt(s.hit));
        auto held = holds_.find(p.id);
        if (held != holds_.end()) {
            Hold &h = held->second;
            float now[3];
            for (int k = 0; k < 3; ++k) now[k] = p.origin[k] + (len > 1e-9f ? p.dir[k] / len : 0) * h.dist;
            if (p.pressed) {
                Follow(h, now, p.origin);
                if (h.kind == Kind::Move) scenes = world_.Scenes();   // it moved
            } else {
                if (h.dragging) std::memcpy(h.last, now, sizeof now);   // it ends where it's let go
                Release(h, s.found && s.hit.part == chrome::Part::Close && s.hit.app == h.app && s.hit.scene == h.scene);
                holds_.erase(held);
            }
        } else if (p.pressed && !down_[p.id]) {
            holds_[p.id] = Press(s.hit, s.found, p.source);
            holds_[p.id].what = Line(p.id, s.found, s.hit);
        }
        if (!lit && s.found) lit = &s.hit, litFound = true;
    }
    // rays no longer given: a drag ends where it was; nothing is tapped
    for (auto it = holds_.begin(); it != holds_.end();) {
        if (!(it->first & kTouch) && !down.count(it->first)) {
            if (it->second.kind == Kind::Target && it->second.dragging) Send(it->second, FT_DRAG_END, it->second.last);
            it = holds_.erase(it);
        } else {
            ++it;
        }
    }
    down_ = down;

    // fingertips: only apps' input targets, pressed by being inside
    std::map<uint32_t, bool> tips;
    for (const Touch &t : touches) {
        const uint32_t key = t.id | kTouch;
        tips[key] = true;
        auto held = holds_.find(key);
        if (held != holds_.end()) {
            Hold &h = held->second;
            if (Outside(h.entityWorld, h.centre, h.half, t.tip) <= kTouchOut) {
                Follow(h, t.tip, nullptr);
            } else {
                Release(h, false);
                holds_.erase(held);
            }
            continue;
        }
        for (const world::Target &tg : targets) {
            if (!tg.input || Outside(tg.world, tg.centre, tg.half, t.tip) > kTouchIn) continue;
            float sc[3], sh[3];
            ClipBox(tg, sc, sh);
            if (Outside(tg.scenePose, sc, sh, t.tip) > 0) continue;   // the part of it outside its scene
            Hold h;
            h.slack = kDragStart;
            h.kind = Kind::Target, h.app = tg.app, h.scene = tg.scene, h.entity = tg.entity, h.source = FT_SRC_TOUCH, h.gesture = ++gestures_;
            h.entityWorld = tg.world, h.sceneInverse = SceneInverse(world_, tg.app, tg.scene);
            std::memcpy(h.centre, tg.centre, sizeof h.centre), std::memcpy(h.half, tg.half, sizeof h.half);
            std::memcpy(h.start, t.tip, sizeof h.start), std::memcpy(h.last, t.tip, sizeof h.last);
            holds_[key] = h;
            break;
        }
    }
    for (auto it = holds_.begin(); it != holds_.end();) {
        if ((it->first & kTouch) && !tips.count(it->first)) {   // the hand went: a touch let go
            Release(it->second, false);
            it = holds_.erase(it);
        } else {
            ++it;
        }
    }

    // what's lit up: what the first ray to meet something is on
    uint64_t app = 0;
    uint32_t entity = 0, scene = 0;
    chrome::Part part = chrome::Part::None;
    if (litFound) {
        if (lit->part == chrome::Part::Bar || lit->part == chrome::Part::Close) app = lit->app, scene = lit->scene, part = lit->part;
        else if (lit->part == chrome::Part::None && lit->hover) app = lit->app, entity = lit->entity;
    }
    world_.Hover(part == chrome::Part::None ? app : 0, entity);
    if (part != hoverPart_ || (part != chrome::Part::None && (app != hoverApp_ || scene != hoverScene_))) ++version_;
    hoverApp_ = part == chrome::Part::None ? 0 : app, hoverScene_ = scene, hoverPart_ = part;
    if (!Same(dots, dots_)) dots_ = std::move(dots), ++version_;
    seen_ = std::move(seen);
}

void Input::AddDraws(std::vector<world::Draw> &out) {
    chrome_.AddDraws(world_.gpu(), world_.Scenes(), hoverApp_, hoverScene_, hoverPart_, out);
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
