// What a fingertip is on (reach.h).
#include "reach.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace reach {

namespace {

constexpr float kFaces = 0.7f;      // a flat thing facing its scene's front within 45 degrees is only pressed from there
constexpr float kPoints = 0.15f;    // how much of a finger's length has to point into a face for it to press it

}  // namespace

Body::Body(const world::Target &tg) : shape_(shape::ShapeOf(tg)), mesh_(tg.mesh) {
    ok_ = math34::Inverse(tg.world, inv_) && math34::Inverse(tg.scenePose, sceneInv_);
    std::memcpy(clipLo_, tg.clipLo, sizeof clipLo_), std::memcpy(clipHi_, tg.clipHi, sizeof clipHi_);
    const float *m = tg.world.m;
    float half[3];
    for (int k = 0; k < 3; ++k) scale_[k] = std::sqrt(m[k] * m[k] + m[4 + k] * m[4 + k] + m[8 + k] * m[8 + k]), half[k] = shape_.h[k] * scale_[k];
    if (!ok_ || shape_.kind != shape::Shape::Box) return;
    for (int k = 0; k < 3; ++k)
        if (half[k] < half[thin_]) thin_ = k;
    flat_ = half[thin_] <= kFlat;
    for (int k = 0; k < 3; ++k) flat_ = flat_ && (k == thin_ || half[k] > 2 * half[thin_]);
    if (!flat_) return;
    float facing = 0, len = 0;
    for (int k = 0; k < 3; ++k) {
        face_[k] = m[k * 4 + thin_] / scale_[thin_];
        facing += face_[k] * tg.scenePose.m[k * 4 + 2], len += tg.scenePose.m[k * 4 + 2] * tg.scenePose.m[k * 4 + 2];
    }
    either_ = std::fabs(facing) < kFaces * std::sqrt(len);
    if (facing < 0) sign_ = -1;
    for (float &f : face_) f *= sign_;
}

float Body::Height(const float p[3]) const {
    float q[3];
    math34::Apply(inv_, p, q);
    return (sign_ * (q[thin_] - shape_.c[thin_]) - shape_.h[thin_]) * scale_[thin_];
}

float Body::Side(const float p[3]) const {
    float q[3], worst = -1e30f;
    math34::Apply(inv_, p, q);
    for (int k = 0; k < 3; ++k)
        if (k != thin_) worst = std::max(worst, (std::fabs(q[k] - shape_.c[k]) - shape_.h[k]) * scale_[k]);
    return worst;
}

float Body::Gap(const float p[3]) const {
    if (!ok_) return 1e30f;
    float q[3];
    math34::Apply(inv_, p, q);
    for (int k = 0; k < 3; ++k) q[k] -= shape_.c[k];
    const float least = std::min(scale_[0], std::min(scale_[1], scale_[2]));
    if (shape_.kind == shape::Shape::Ball) {
        const float e[3] = {q[0] / shape_.h[0], q[1] / shape_.h[1], q[2] / shape_.h[2]};
        return (shape::Length(e) - 1) * std::min(shape_.h[0] * scale_[0], std::min(shape_.h[1] * scale_[1], shape_.h[2] * scale_[2]));
    }
    if (shape_.kind == shape::Shape::Capsule) {
        float up;
        const float r = shape::CapsuleRadius(shape_, up);
        q[1] -= std::min(std::max(q[1], -up), up);
        return (shape::Length(q) - r) * least;
    }
    float out = 0, in = -1e30f;
    for (int k = 0; k < 3; ++k) {
        const float d = (std::fabs(q[k]) - shape_.h[k]) * scale_[k];
        in = std::max(in, d), out += d > 0 ? d * d : 0;
    }
    return in > 0 ? std::sqrt(out) : in;
}

void Body::Onto(const float p[3], float out[3]) const {
    const float by = flat_ ? Height(p) : 0;
    for (int k = 0; k < 3; ++k) out[k] = p[k] - face_[k] * by;
}

bool Body::InScene(const float p[3]) const {
    float q[3];
    math34::Apply(sceneInv_, p, q);
    for (int k = 0; k < 3; ++k)
        if (q[k] < clipLo_[k] || q[k] > clipHi_[k]) return false;
    return true;
}

bool Body::Into(const float points[3]) const {
    if (shape::Length(points) < 1e-6f) return true;
    const float in = -shape::Dot(points, face_);
    return (either_ ? std::fabs(in) : in) >= kPoints;
}

void Body::Choose(const float p[3]) {
    if (!flat_ || !either_) return;
    float q[3];
    math34::Apply(inv_, p, q);
    const float side = q[thin_] < shape_.c[thin_] ? -1.f : 1.f;
    if (side != sign_)
        for (float &f : face_) f = -f;
    sign_ = side;
}

bool Body::Pressed(const Way &way, float &along) const {
    along = 0;
    if (!ok_) return false;
    if (!way.moved) return Gap(way.to) <= kIn && InScene(way.to);
    float at[3];
    if (flat_) {
        Body it = *this;
        it.Choose(way.from);
        const float was = it.Height(way.from), now = it.Height(way.to);
        if (!(was > kIn) || now > kIn || !it.Into(way.points)) return false;
        along = (was - kIn) / (was - now);
        for (int k = 0; k < 3; ++k) at[k] = way.from[k] + (way.to[k] - way.from[k]) * along;
        return it.Side(at) <= kEdge && InScene(at);
    }
    float o[3], d[3];
    const float dir[3] = {way.to[0] - way.from[0], way.to[1] - way.from[1], way.to[2] - way.from[2]};
    if (shape::Length(dir) < 1e-6f) return false;
    math34::Apply(inv_, way.from, o), math34::ApplyDir(inv_, dir, d);
    shape::Shape grown = shape_;
    if (shape_.kind != shape::Shape::Mesh) {   // (a mesh is met at its triangles, from either side)
        if (Gap(way.from) <= kIn) return false;   // in it already: it hasn't gone in
        for (int k = 0; k < 3; ++k) grown.h[k] += kIn / std::max(scale_[k], 1e-6f);
    }
    if (!shape::Meets(grown, o, d, 0, 1, along)) return false;
    for (int k = 0; k < 3; ++k) at[k] = way.from[k] + dir[k] * along;
    return InScene(at);
}

}  // namespace reach
