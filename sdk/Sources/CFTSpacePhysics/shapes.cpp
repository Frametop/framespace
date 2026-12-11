// Shapes for Jolt (shapes.h). Things in an app's space are small, centimetres across, so corners
// are rounded far less than Jolt's 5 cm.
#include "shapes.h"

#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace JPH;

namespace {

constexpr float kThinnest = 0.0005f;   // half of it: a sheet of paper has no inside for anything to be in
constexpr int kHullPoints = 128;

float Rounding(float smallest) { return std::min(0.05f, smallest * 0.1f); }

ShapeRefC Box(Vec3 half) {
    half = Vec3::sMax(half.Abs(), Vec3::sReplicate(kThinnest));
    return new BoxShape(half, Rounding(half.ReduceMin()));
}

std::vector<Vec3> Points(const ftp_shape &s) {
    std::vector<Vec3> out;
    out.reserve(s.point_count);
    for (uint32_t i = 0; i < s.point_count; i++) {
        Vec3 p(s.points[i * 3], s.points[i * 3 + 1], s.points[i * 3 + 2]);
        if (!p.IsNaN()) out.push_back(p);
    }
    return out;
}

// The points furthest out each way, all round: what a hull of many points comes to.
std::vector<Vec3> Outermost(const std::vector<Vec3> &all) {
    std::vector<size_t> kept;
    for (int i = 0; i < kHullPoints; i++) {
        float y = 1 - (i + 0.5f) * 2 / kHullPoints, r = std::sqrt(1 - y * y), a = i * 2.39996323f;   // the golden angle
        Vec3 way(r * std::cos(a), y, r * std::sin(a));
        size_t best = 0;
        for (size_t k = 1; k < all.size(); k++)
            if (all[k].Dot(way) > all[best].Dot(way)) best = k;
        kept.push_back(best);
    }
    std::sort(kept.begin(), kept.end());
    kept.erase(std::unique(kept.begin(), kept.end()), kept.end());
    std::vector<Vec3> out;
    for (size_t k : kept) out.push_back(all[k]);
    return out;
}

// The hull round the points, or the box when they have none (flat ones, or too few).
ShapeRefC Hull(const ftp_shape &s) {
    std::vector<Vec3> p = Points(s);
    if (p.empty()) return nullptr;
    AABox box;
    for (Vec3 v : p) box.Encapsulate(v);
    Vec3 half = box.GetExtent();
    if (half.ReduceMin() > kThinnest) {
        if (p.size() > kHullPoints) p = Outermost(p);
        ConvexHullShapeSettings h(p.data(), int(p.size()), Rounding(half.ReduceMin()));
        h.mHullTolerance = std::min(1e-3f, half.ReduceMin() * 0.01f);
        Shape::ShapeResult r = h.Create();
        if (r.IsValid()) return r.Get();
    }
    ShapeRefC round = Box(half);
    if (box.GetCenter().IsNearZero()) return round;
    return new RotatedTranslatedShape(box.GetCenter(), Quat::sIdentity(), round);
}

ShapeRefC Mesh(const ftp_shape &s) {
    VertexList v;
    v.reserve(s.point_count);
    for (uint32_t i = 0; i < s.point_count; i++) {
        Float3 p(s.points[i * 3], s.points[i * 3 + 1], s.points[i * 3 + 2]);
        v.push_back(Vec3(p).IsNaN() ? Float3(0, 0, 0) : p);
    }
    IndexedTriangleList t;
    for (uint32_t i = 0; i + 2 < s.index_count; i += 3) {
        uint32_t a = s.indices[i], b = s.indices[i + 1], c = s.indices[i + 2];
        if (std::max({a, b, c}) < s.point_count) t.push_back(IndexedTriangle(a, b, c));
    }
    if (t.empty()) return nullptr;
    Shape::ShapeResult r = MeshShapeSettings(std::move(v), std::move(t)).Create();
    return r.IsValid() ? r.Get() : nullptr;
}

ShapeRefC Piece(const ftp_shape &s, bool dynamic) {
    switch (s.kind) {
    case FTP_BOX: return Box(Vec3(s.size[0], s.size[1], s.size[2]));
    case FTP_BALL: return new SphereShape(std::max(s.size[0], kThinnest));
    case FTP_CAPSULE:
        if (s.size[1] < 1e-5f) return new SphereShape(std::max(s.size[0], kThinnest));
        return new CapsuleShape(s.size[1], std::max(s.size[0], kThinnest));
    case FTP_HULL: return Hull(s);
    case FTP_MESH: {
        ShapeRefC m = dynamic ? nullptr : Mesh(s);
        return m ? m : Hull(s);
    }
    default: return nullptr;
    }
}

}  // namespace

ShapeRefC FtpShape(const ftp_shape *pieces, uint32_t n, bool dynamic, bool &nothing) {
    struct Placed {
        ShapeRefC shape;
        Vec3 pos;
        Quat rot;
    };
    std::vector<Placed> all;
    for (uint32_t i = 0; i < n; i++) {
        const ftp_shape &s = pieces[i];
        ShapeRefC p = Piece(s, dynamic);
        if (!p) continue;
        Quat q(s.rot[0], s.rot[1], s.rot[2], s.rot[3]);
        all.push_back({p, Vec3(s.pos[0], s.pos[1], s.pos[2]), q.LengthSq() > 1e-6f ? q.Normalized() : Quat::sIdentity()});
    }
    nothing = all.empty();
    if (nothing) return new SphereShape(0.001f);
    if (all.size() == 1) {
        const Placed &a = all[0];
        if (a.pos.IsNearZero() && a.rot.IsClose(Quat::sIdentity())) return a.shape;
        return new RotatedTranslatedShape(a.pos, a.rot, a.shape);
    }
    StaticCompoundShapeSettings c;
    for (const Placed &a : all) c.AddShape(a.pos, a.rot, a.shape);
    Shape::ShapeResult r = c.Create();
    return r.IsValid() ? r.Get() : all[0].shape;
}
