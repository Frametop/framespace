// The shapes that are hit in the shared space (shape.h).
#include "shape.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace shape {

float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
float Length(const float v[3]) { return std::sqrt(Dot(v, v)); }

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

float CapsuleRadius(const Shape &s, float &up) {
    const float r = std::min(std::min(s.h[0], s.h[2]), s.h[1]);
    up = s.h[1] - r;
    return r;
}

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

namespace {

// The stretch of a ray inside the unit ball, of a ray already moved into its space.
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

// ...and inside the upright capsule: its two ends and the tube between them.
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

}  // namespace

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

}  // namespace shape
