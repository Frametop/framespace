// What a ray or a fingertip is on (pick.h).
#include "pick.h"

#include "shape.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pick {

namespace {

constexpr float kHelp = 0.02f;                            // a ray this far off a button is helped onto it: radians (1.1 degrees)...
constexpr float kHelpLeast = 0.003f, kHelpMost = 0.035f;  // ...but at least and at most this many metres
constexpr float kHelpKept = 1.4f;                         // times that, for the one it's on already
constexpr float kHelpOver = 0.5f;                         // and times this, off something that takes presses itself
constexpr float kHelpIn = 0.98f;                          // how far out from its middle the point it's helped to is

using math34::M;
using namespace shape;

// Where the ray meets the part of a target inside its scene's bounds: what sticks out of its
// scene can't take a press meant for something else.
bool MeetsTarget(const world::Target &tg, const float origin[3], const float dir[3], float &t) {
    const Ray scene(tg.scenePose, origin, dir), own(tg.world, origin, dir);
    float from, to;
    return scene.ok && own.ok && InBox(BoxOf(tg.clipLo, tg.clipHi), scene.o, scene.d, from, to) && Meets(ShapeOf(tg), own.o, own.d, from, to, t);
}

Hit HitOf(const world::Target &tg) {
    Hit h;
    h.app = tg.app, h.scene = tg.scene, h.entity = tg.entity, h.input = tg.input, h.lights = tg.lights, h.world = tg.world;
    return h;
}

Hit HitOf(const world::Placed &s, chrome::Part part) {
    Hit h;
    h.app = s.app, h.scene = s.scene, h.part = part, h.world = s.pose;
    h.input = part != chrome::Part::Glass;   // glass only stops the ray
    return h;
}

Shape PartOf(const world::Placed &s, chrome::Part part) {
    Shape b;
    chrome::Box(s, part, b.c, b.h, part != chrome::Part::Glass);
    return b;
}

// A button and the shape it's hit as, for the ray to be helped onto.
struct Near {
    float angle = 1e30f;   // how far off the ray it is
    Hit hit;
};

// `hit`, shaped `s`, if it's nearer to the ray than `best` and near enough to help the ray onto.
void Help(const Shape &s, Hit hit, const float origin[3], const float dir[3], float before, float times, Near &best) {
    const Ray own(hit.world, origin, dir);
    const float dd = own.ok ? Dot(own.d, own.d) : 0;
    if (!(dd > 1e-12f)) return;
    auto along = [&](const float p[3]) {
        const float q[3] = {p[0] - own.o[0], p[1] - own.o[1], p[2] - own.o[2]};
        return std::max(0.f, Dot(q, own.d) / dd);
    };
    // back and forth between the nearest point of the shape and the nearest of the ray, from where
    // the ray starts: of points as near as each other, the first along it
    float t = 0, c[3];
    for (int i = 0; i < 24; ++i) {
        const float p[3] = {own.o[0] + own.d[0] * t, own.o[1] + own.d[1] * t, own.o[2] + own.d[2] * t};
        Nearest(s, p, c);
        t = along(c);
    }
    for (int k = 0; k < 3; ++k) c[k] = s.c[k] + (c[k] - s.c[k]) * kHelpIn;
    math34::Apply(hit.world, c, hit.point);
    const float q[3] = {hit.point[0] - origin[0], hit.point[1] - origin[1], hit.point[2] - origin[2]};
    hit.t = Dot(q, dir);
    if (hit.t <= 0 || hit.t > before) return;
    for (int k = 0; k < 3; ++k) hit.off[k] = hit.point[k] - origin[k] - dir[k] * hit.t;
    const float far = Length(hit.off), angle = far / hit.t;
    if (angle < best.angle && far <= times * std::min(std::max(kHelp * hit.t, kHelpLeast), kHelpMost)) best.angle = angle, best.hit = hit;
}

bool Unit(const float dir[3], float d[3]) {
    const float len = Length(dir);
    if (!(len > 1e-9f) || !std::isfinite(len)) return false;
    for (int k = 0; k < 3; ++k) d[k] = dir[k] / len;
    return true;
}

}  // namespace

bool Cast(const std::vector<world::Target> &targets, const std::vector<world::Placed> &scenes, const float origin[3], const float dir[3], Hit &out) {
    float d[3];
    if (!Unit(dir, d)) return false;
    bool found = false;
    float t = 0;
    for (const world::Target &tg : targets)
        if (MeetsTarget(tg, origin, d, t) && (!found || t < out.t)) found = true, out = HitOf(tg), out.t = t;
    for (const world::Placed &s : scenes) {
        if (s.kind == FT_IMMERSIVE) continue;
        const Ray own(s.pose, origin, d);
        if (!own.ok) continue;
        for (chrome::Part part : {chrome::Part::Bar, chrome::Part::Close, chrome::Part::Glass}) {
            if (part == chrome::Part::Glass && s.kind != FT_WINDOW) continue;
            if (Meets(PartOf(s, part), own.o, own.d, 0, 1e30f, t) && (!found || t < out.t)) found = true, out = HitOf(s, part), out.t = t;
        }
    }
    if (found)
        for (int k = 0; k < 3; ++k) out.point[k] = origin[k] + d[k] * out.t;
    return found;
}

bool Aim(const std::vector<world::Target> &targets, const std::vector<world::Placed> &scenes, const float origin[3], const float dir[3],
         const Hit *kept, Hit &out) {
    float d[3];
    if (!Unit(dir, d)) return false;
    const bool found = Cast(targets, scenes, origin, d, out);
    if (found && out.button()) return true;
    // what stands in front of it still stops the ray; what it lies on, or just in front of, doesn't
    const float before = found ? out.t + 0.02f + 3 * std::min(kHelp * out.t, kHelpMost) : 1e30f;
    const float over = found && out.input ? kHelpOver : 1;
    Near best;
    auto help = [&](const Shape &s, const Hit &hit) { Help(s, hit, origin, d, before, over * (kept && kept->Same(hit) ? kHelpKept : 1), best); };
    for (const world::Target &tg : targets) {
        const Hit hit = HitOf(tg);
        if (!hit.button()) continue;
        const float was = best.angle;
        const Hit other = best.hit;
        help(ShapeOf(tg), hit);
        if (best.angle < was && !InScene(tg, best.hit.point)) best.angle = was, best.hit = other;   // the part of it outside its scene
    }
    for (const world::Placed &s : scenes) {
        if (s.kind == FT_IMMERSIVE) continue;
        for (chrome::Part part : {chrome::Part::Bar, chrome::Part::Close}) help(PartOf(s, part), HitOf(s, part));
    }
    if (best.angle > 1e29f) return found;
    out = best.hit;
    return true;
}

bool InScene(const world::Target &tg, const float tip[3]) {
    M inv;
    if (!math34::Inverse(tg.scenePose, inv)) return false;
    float p[3];
    math34::Apply(inv, tip, p);
    for (int k = 0; k < 3; ++k)
        if (p[k] < tg.clipLo[k] || p[k] > tg.clipHi[k]) return false;
    return true;
}

}  // namespace pick
