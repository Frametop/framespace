// Hands touching the shared space (touch.h).
#include "touch.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace touch {

namespace {

constexpr float kOut = 0.012f;          // a fingertip lets go this far in front of a flat thing...
constexpr float kOutSolid = 0.02f;      // ...this far outside a solid one...
constexpr float kOff = 0.02f;           // ...or this far off a flat one's edges
constexpr float kDragFlat = 0.01f;      // how far a finger moves along a face, or in a solid thing, before that's a drag
constexpr float kDragSolid = 0.02f;
constexpr float kDragPinch = 0.01f;     // and a pinch that has hold of it
constexpr double kGrace = 0.15;         // seconds a hand may be out of sight and still hold what it held
constexpr float kPinchIn = 0.02f;       // a pinch this near to something picks it up
constexpr float kNearIn = 0.075f, kNearOut = 0.11f;   // a hand this near to something is at it, till it's this far
constexpr float kHover = 0.05f, kHoverSolid = 0.03f;  // a fingertip this near to something lights it up
constexpr float kRaise = 0.008f;        // how far a window's button rises to a fingertip...
constexpr float kRaiseAt = 0.03f;       // ...all the way when it's this near

bool IsPart(const pick::Hit &h, chrome::Part p) { return h.part == p; }

// How far what `body` faces is raised for a fingertip `height` in front of it.
float Raised(float height) {
    const float t = std::min(std::max((kHover - height) / (kHover - kRaiseAt), 0.f), 1.f);
    return std::max(0.f, std::min(height, kRaise * t * t * (3 - 2 * t)));
}

glow::On Lit(const hold::Hold &h, const reach::Body &body, const float tip[3], bool pressed) {
    glow::On on;
    on.thing = h.thing, on.pressed = pressed;
    body.Onto(tip, on.at);
    if (body.flat()) on.raise = Raised(body.Height(tip)), std::memcpy(on.out, body.face(), sizeof on.out);
    return on;
}

}  // namespace

std::vector<Touching::Goal> Touching::Goals(const std::vector<world::Target> &targets, const std::vector<world::Placed> &scenes) {
    std::vector<Goal> out;
    for (const world::Target &tg : targets) {
        if (!tg.input) continue;
        Goal g;
        g.hit.app = tg.app, g.hit.scene = tg.scene, g.hit.entity = tg.entity, g.hit.input = true, g.hit.lights = tg.lights, g.hit.world = tg.world;
        g.body = reach::Body(tg);
        out.push_back(g);
    }
    for (const world::Placed &s : scenes) {
        if (s.kind == FT_IMMERSIVE) continue;
        for (chrome::Part part : {chrome::Part::Bar, chrome::Part::Close, chrome::Part::Glass}) {
            if (part == chrome::Part::Glass && s.kind != FT_WINDOW) continue;
            world::Target tg;
            tg.world = tg.scenePose = s.pose;
            if (part == chrome::Part::Close) tg.shape = FT_IN_ROUND;
            chrome::Box(s, part, tg.centre, tg.half, part == chrome::Part::Bar);
            Goal g;
            g.hit.app = s.app, g.hit.scene = s.scene, g.hit.part = part, g.hit.world = s.pose, g.hit.input = part != chrome::Part::Glass;
            g.body = reach::Body(tg);
            out.push_back(g);
        }
    }
    return out;
}

bool Touching::Near(uint32_t hand) const {
    const auto n = near_.find(hand);
    return n != near_.end() && n->second;
}

void Touching::Near(const std::vector<Touch> &touches, const std::vector<Goal> &goals) {
    std::map<uint32_t, float> gaps;
    for (const Touch &t : touches) {
        if (!t.hand) continue;
        float &gap = gaps.emplace(t.hand, 1e30f).first->second;
        for (const Goal &g : goals) gap = std::min(gap, g.body.Gap(t.tip));
    }
    std::map<uint32_t, bool> now;
    for (const auto &g : gaps) now[g.first] = g.second < (Near(g.first) ? kNearOut : kNearIn);
    near_ = std::move(now);
}

// One finger at a time presses a thing: two on one button are one press.
bool Touching::Taken(const pick::Hit &hit) const {
    for (const auto *held : {&tips_, &pinched_})
        for (const auto &o : *held) {
            const hold::Hold &h = o.second.h;
            if (h.app == hit.app && h.scene == hit.scene && h.entity == hit.entity && (hit.part == chrome::Part::None ? h.kind == hold::Kind::Target : h.kind != hold::Kind::Target)) return true;
        }
    return false;
}

void Touching::DropHand(uint32_t hand) {
    for (auto it = tips_.begin(); it != tips_.end();) {
        if (it->second.hand != hand) { ++it; continue; }
        teller_.Drop(it->second.h);
        it = tips_.erase(it);
    }
}

void Touching::Pinches(const std::vector<Pinch> &pinches, const std::vector<Goal> &goals, const float *eye) {
    for (auto &p : pinched_) p.second.seen = false;
    std::map<uint32_t, bool> down;
    for (const Pinch &p : pinches) {
        down[p.hand] = p.down;
        const auto held = pinched_.find(p.hand);
        if (held != pinched_.end()) {
            Held &h = held->second;
            h.seen = true, h.gone = 0;
            if (!p.down) {
                teller_.Release(h.h, false);
                pinched_.erase(held);
                continue;
            }
            float at[3];
            h.body.Onto(p.at, at);
            teller_.Follow(h.h, at, eye ? eye : p.at);
            continue;
        }
        const auto was = down_.find(p.hand);
        if (!p.down || (was != down_.end() && was->second)) continue;   // it closes on what it picks up
        const Goal *best = nullptr;
        float least = kPinchIn;
        for (const Goal &g : goals) {
            if (!g.hit.input || IsPart(g.hit, chrome::Part::Close)) continue;
            const float gap = g.body.Gap(p.at);
            if (gap <= least && g.body.InScene(p.at)) best = &g, least = gap;
        }
        if (!best) continue;
        DropHand(p.hand);   // the fingertips that pinched it don't touch it too
        if (Taken(best->hit)) continue;
        Held h;
        h.body = best->body, h.hand = p.hand, h.seen = true;
        pick::Hit hit = best->hit;
        h.body.Choose(p.at);
        h.body.Onto(p.at, hit.point);
        h.h = teller_.Press(hit, FT_SRC_PINCH, kDragPinch);
        pinched_[p.hand] = h;
    }
    down_ = std::move(down);
}

void Touching::Press(uint32_t key, const Goal &g, const float at[3], uint32_t hand) {
    Held h;
    h.body = g.body, h.hand = hand, h.seen = true;
    pick::Hit hit = g.hit;
    h.body.Choose(at);
    h.body.Onto(at, hit.point);
    h.h = teller_.Press(hit, FT_SRC_TOUCH, h.body.flat() ? kDragFlat : kDragSolid);
    tips_[key] = h;
}

void Touching::Tip(const Touch &t, const std::vector<Goal> &goals, std::vector<glow::On> &lit) {
    auto held = tips_.find(t.id);
    // one that went right through something and out again between two sightings presses it and lets it go
    if (held == tips_.end()) {
        if (t.hand && pinched_.count(t.hand)) return;
        if (t.palm)
            for (const auto &o : tips_)
                if (o.second.hand == t.hand) return;
        reach::Way way;
        std::memcpy(way.from, t.from, sizeof way.from), std::memcpy(way.to, t.tip, sizeof way.to), std::memcpy(way.points, t.points, sizeof way.points);
        way.moved = t.moved;
        const Goal *best = nullptr;
        float first = 2, along;
        for (const Goal &g : goals) {
            if (!g.hit.input || IsPart(g.hit, chrome::Part::Bar) || !g.body.Pressed(way, along) || Taken(g.hit)) continue;
            if (along < first || !best) best = &g, first = along;
        }
        if (!best) {   // not touching anything: what it's about to touch lights up
            float least = kHover;
            for (const Goal &g : goals) {
                if (!g.hit.input || IsPart(g.hit, chrome::Part::Bar)) continue;
                const bool flat = g.body.flat();
                const float gap = flat ? g.body.Height(t.tip) : g.body.Gap(t.tip);
                if (gap >= (flat ? least : std::min(least, kHoverSolid)) || gap < 0) continue;
                if (flat && (g.body.Side(t.tip) > 0 || !g.body.Into(t.points))) continue;
                best = &g, least = gap;
            }
            if (!best || !hold::ThingOf(best->hit)) return;
            hold::Hold h;
            h.thing = hold::ThingOf(best->hit);
            lit.push_back(Lit(h, best->body, t.tip, false));
            return;
        }
        float at[3];
        for (int k = 0; k < 3; ++k) at[k] = t.moved ? t.from[k] + (t.tip[k] - t.from[k]) * first : t.tip[k];
        Press(t.id, *best, at, t.hand);
        held = tips_.find(t.id);
        held->second.palm = t.palm;
    }
    Held &h = held->second;
    h.seen = true, h.gone = 0;
    const bool flat = h.body.flat();
    const bool out = flat ? h.body.Height(t.tip) > kOut || h.body.Side(t.tip) > kOff : h.body.Gap(t.tip) > kOutSolid;
    if (out) {
        teller_.Release(h.h, true);
        tips_.erase(held);
        return;
    }
    if (h.h.kind == hold::Kind::Target) {
        float at[3];
        h.body.Onto(t.tip, at);
        teller_.Follow(h.h, at, at);
    }
    lit.push_back(Lit(h.h, h.body, t.tip, true));
}

void Touching::Cancel() {
    for (auto *held : {&tips_, &pinched_}) {
        for (auto &item : *held) teller_.Drop(item.second.h);
        held->clear();
    }
    down_.clear();
    near_.clear();
}

void Touching::Tick(const std::vector<Touch> &touches, const std::vector<Pinch> &pinches, const std::vector<world::Target> &targets,
                    const std::vector<world::Placed> &scenes, const float *eye, double dt, std::vector<glow::On> &lit) {
    if (touches.empty() && pinches.empty() && tips_.empty() && pinched_.empty()) {
        near_.clear(), down_.clear();
        return;
    }
    const std::vector<Goal> goals = Goals(targets, scenes);
    Near(touches, goals);
    Pinches(pinches, goals, eye);
    for (auto &h : tips_) h.second.seen = false;
    for (bool palms : {false, true})   // fingertips first: a palm gives way to them
        for (const Touch &t : touches)
            if (t.palm == palms) Tip(t, goals, lit);
    for (auto *held : {&tips_, &pinched_})
        for (auto it = held->begin(); it != held->end();) {
            Held &h = it->second;
            if (!h.seen && (h.gone += dt) >= kGrace) {
                teller_.Drop(h.h);
                it = held->erase(it);
                continue;
            }
            ++it;
        }
    for (const auto &p : pinched_) lit.push_back(Lit(p.second.h, p.second.body, p.second.h.last, true));
}

}  // namespace touch
