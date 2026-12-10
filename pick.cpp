// What a ray or a fingertip is on (pick.h).
#include "pick.h"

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

float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
float Length(const float v[3]) { return std::sqrt(Dot(v, v)); }

// What's hit, in its own space.
struct Shape {
    enum Kind { Box, Ball, Capsule, Mesh } kind = Box;
    float c[3], h[3];
    const world::HitMesh *mesh = nullptr;
};

Shape BoxOf(const float lo[3], const float hi[3]) {
    Shape s;
    for (int k = 0; k < 3; ++k) s.c[k] = (lo[k] + hi[k]) / 2, s.h[k] = (hi[k] - lo[k]) / 2;
    return s;
}

Shape ShapeOf(const world::Target &tg) {
    Shape s;
    std::memcpy(s.c, tg.centre, sizeof s.c), std::memcpy(s.h, tg.half, sizeof s.h);
    const bool solid = s.h[0] > 1e-6f && s.h[1] > 1e-6f && s.h[2] > 1e-6f;   // a flat one has only a box
    if ((tg.shape & FT_IN_MESH) && tg.mesh) s.kind = Shape::Mesh, s.mesh = tg.mesh.get();
    else if ((tg.shape & FT_IN_CAPSULE) && solid) s.kind = Shape::Capsule;
    else if ((tg.shape & FT_IN_ROUND) && solid) s.kind = Shape::Ball;
    return s;
}

// A capsule's radius, and how far its ends' middles are from its own, up and down.
float CapsuleRadius(const Shape &s, float &up) {
    const float r = std::min(std::min(s.h[0], s.h[2]), s.h[1]);
    up = s.h[1] - r;
    return r;
}

// The stretch of the ray `o + t d` (d not unit: t is the room's metres) inside the box, from 0 on.
bool InBox(const Shape &s, const float o[3], const float d[3], float &in, float &out) {
    double near = 0, far = 1e30;
    for (int k = 0; k < 3; ++k) {
        const double lo = s.c[k] - s.h[k], hi = s.c[k] + s.h[k];
        if (std::fabs(d[k]) < 1e-12) {
            if (o[k] < lo || o[k] > hi) return false;
            continue;
        }
        double a = (lo - o[k]) / d[k], b = (hi - o[k]) / d[k];
        if (a > b) std::swap(a, b);
        near = std::max(near, a), far = std::min(far, b);
        if (near > far) return false;
    }
    in = float(near), out = float(far);
    return true;
}

// ...inside the unit ball, of a ray already moved into its space.
bool InUnitBall(const double o[3], const double d[3], double &in, double &out) {
    const double a = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], b = o[0] * d[0] + o[1] * d[1] + o[2] * d[2],
                 c = o[0] * o[0] + o[1] * o[1] + o[2] * o[2] - 1;
    const double under = b * b - a * c;
    if (!(a > 0) || under < 0) return false;
    const double root = std::sqrt(under);
    in = (-b - root) / a, out = (-b + root) / a;
    return out >= 0;
}

bool InBall(const Shape &s, const float o[3], const float d[3], float &in, float &out) {
    double q[3], e[3], a, b;
    for (int k = 0; k < 3; ++k) q[k] = double(o[k] - s.c[k]) / s.h[k], e[k] = double(d[k]) / s.h[k];
    if (!InUnitBall(q, e, a, b)) return false;
    in = float(std::max(a, 0.0)), out = float(b);
    return true;
}

// ...inside the upright capsule: its two ends and the tube between them.
bool InCapsule(const Shape &s, const float o[3], const float d[3], float &in, float &out) {
    float up;
    const double r = CapsuleRadius(s, up);
    double near = 1e30, far = -1e30;
    const double q[3] = {o[0] - s.c[0], o[1] - s.c[1], o[2] - s.c[2]};
    for (const double end : {double(up), -double(up)}) {
        const double p[3] = {q[0] / r, (q[1] - end) / r, q[2] / r}, e[3] = {d[0] / r, d[1] / r, d[2] / r};
        double a, b;
        if (InUnitBall(p, e, a, b)) near = std::min(near, a), far = std::max(far, b);
    }
    const double a = double(d[0]) * d[0] + double(d[2]) * d[2], b = q[0] * d[0] + q[2] * d[2], c = q[0] * q[0] + q[2] * q[2] - r * r;
    const double under = b * b - a * c;
    if (a > 1e-12 && under >= 0)
        for (const double t : {(-b - std::sqrt(under)) / a, (-b + std::sqrt(under)) / a})
            if (std::fabs(q[1] + t * d[1]) <= up) near = std::min(near, t), far = std::max(far, t);
    if (far < near || far < 0) return false;
    in = float(std::max(near, 0.0)), out = float(far);
    return true;
}

// Where the ray first meets one of the mesh's triangles, either side, between `from` and `to`.
bool MeetsMesh(const world::HitMesh &m, const float o[3], const float d[3], float from, float to, float &t) {
    double best = double(to) + 1e-9;
    bool found = false;
    for (size_t i = 0; i + 2 < m.idx.size(); i += 3) {
        const float *a = &m.pos[3 * size_t(m.idx[i])], *b = &m.pos[3 * size_t(m.idx[i + 1])], *c = &m.pos[3 * size_t(m.idx[i + 2])];
        double u[3], v[3], w[3];
        for (int k = 0; k < 3; ++k) u[k] = double(b[k]) - a[k], v[k] = double(c[k]) - a[k], w[k] = double(o[k]) - a[k];
        const double p[3] = {d[1] * v[2] - d[2] * v[1], d[2] * v[0] - d[0] * v[2], d[0] * v[1] - d[1] * v[0]};
        const double det = u[0] * p[0] + u[1] * p[1] + u[2] * p[2];
        if (std::fabs(det) < 1e-18) continue;
        const double x = (w[0] * p[0] + w[1] * p[1] + w[2] * p[2]) / det;
        if (x < 0 || x > 1) continue;
        const double q[3] = {w[1] * u[2] - w[2] * u[1], w[2] * u[0] - w[0] * u[2], w[0] * u[1] - w[1] * u[0]};
        const double y = (d[0] * q[0] + d[1] * q[1] + d[2] * q[2]) / det;
        if (y < 0 || x + y > 1) continue;
        const double at = (v[0] * q[0] + v[1] * q[1] + v[2] * q[2]) / det;
        if (at >= from && at < best) best = at, found = true;
    }
    t = float(best);
    return found;
}

// Where the ray first meets the shape between `from` and `to` along it: at `from`, when it's inside there.
bool Meets(const Shape &s, const float o[3], const float d[3], float from, float to, float &t) {
    float in, out;
    const bool through = s.kind == Shape::Ball ? InBall(s, o, d, in, out) : s.kind == Shape::Capsule ? InCapsule(s, o, d, in, out) : InBox(s, o, d, in, out);
    if (!through) return false;
    in = std::max(in, from), out = std::min(out, to);
    if (in > out) return false;
    if (s.kind == Shape::Mesh) return MeetsMesh(*s.mesh, o, d, in, out, t);
    t = in;
    return true;
}

// The point of the shape nearest to `p` (near enough, for a stretched ball; a mesh's box's).
void Nearest(const Shape &s, const float p[3], float out[3]) {
    float q[3];
    for (int k = 0; k < 3; ++k) q[k] = p[k] - s.c[k];
    if (s.kind == Shape::Ball) {
        const float e[3] = {q[0] / s.h[0], q[1] / s.h[1], q[2] / s.h[2]}, len = Length(e);
        for (int k = 0; k < 3; ++k) out[k] = s.c[k] + (len > 1 ? q[k] / len : q[k]);
    } else if (s.kind == Shape::Capsule) {
        float up;
        const float r = CapsuleRadius(s, up);
        const float y = std::min(std::max(q[1], -up), up);
        q[1] -= y;
        const float len = Length(q), in = len > r ? r / len : 1;
        for (int k = 0; k < 3; ++k) out[k] = s.c[k] + q[k] * in + (k == 1 ? y : 0);
    } else {
        for (int k = 0; k < 3; ++k) out[k] = s.c[k] + std::min(std::max(q[k], -s.h[k]), s.h[k]);
    }
}

// A ray in a space of its own.
struct Ray {
    M inv;
    float o[3], d[3];
    bool ok;
    Ray(const M &world, const float origin[3], const float dir[3]) : ok(math34::Inverse(world, inv)) {
        if (ok) math34::Apply(inv, origin, o), math34::ApplyDir(inv, dir, d);
    }
};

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

float Outside(const world::Target &tg, const float tip[3]) {
    M inv;
    if (!math34::Inverse(tg.world, inv)) return 1e30f;
    float p[3];
    math34::Apply(inv, tip, p);
    const Shape s = ShapeOf(tg);
    float q[3] = {p[0] - s.c[0], p[1] - s.c[1], p[2] - s.c[2]};
    if (s.kind == Shape::Ball) {
        const float e[3] = {q[0] / s.h[0], q[1] / s.h[1], q[2] / s.h[2]};
        return (Length(e) - 1) * std::min(s.h[0], std::min(s.h[1], s.h[2]));
    }
    if (s.kind == Shape::Capsule) {
        float up;
        const float r = CapsuleRadius(s, up);
        q[1] -= std::min(std::max(q[1], -up), up);
        return Length(q) - r;
    }
    float worst = -1e30f;
    for (int k = 0; k < 3; ++k) worst = std::max(worst, std::fabs(q[k]) - s.h[k]);
    return worst;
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
