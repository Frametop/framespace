// Convert the two OpenVR lens coordinates into independent crop centers.
// All input rays are expressed in head space until the predicted draw pose.
#pragma once
#include "cropplan.h"

namespace gaze {
using avatar::Vec;
constexpr double kDegree = 3.141592653589793 / 180;

inline Vec Rotate(const sheetplan::Pose &p, Vec v) {
    auto row = [&](int i) { return p.m[i][0]*v.x + p.m[i][1]*v.y + p.m[i][2]*v.z; };
    return {row(0),row(1),row(2)};
}

// Solve the first two perspective equations at eye z = -1. NDC y is
// positive up. The sheet clip matrix does the one required vertical flip.
inline Vec Unproject(const float (&m)[4][4], double x, double y, const sheetplan::Pose &eye) {
    if (!(std::abs(x) <= 1 && std::abs(y) <= 1)) return {};
    const auto row = [&](int i, int j) { return m[i][j] - (i ? y : x)*m[3][j]; };
    const double a = row(0,0), b = row(0,1), c = row(1,0), d = row(1,1);
    const double u = row(0,2)-row(0,3), v = row(1,2)-row(1,3), det = a*d-b*c;
    if (!(std::abs(det) > 1e-8) || !(m[3][3]-m[3][2] > 0)) return {};
    return Rotate(eye,{(u*d-b*v)/det,(a*v-u*c)/det,-1}).unit();
}

struct Pair {
    Vec dir[2];
    enum Result { Data, Missing, Zero } result = Data;
    bool Valid() const {
        for (auto v : dir)
            if (!v.finite() || !(v.z < -.2) || std::abs(v.norm()-1) > 1e-4) return false;
        double convergence = std::atan2(dir[0].x,-dir[0].z) - std::atan2(dir[1].x,-dir[1].z);
        return convergence >= -3*kDegree && convergence <= 26*kDegree &&
               std::abs(std::asin(dir[0].y) - std::asin(dir[1].y)) <= 3*kDegree;
    }
    bool Near(const Pair &other, double degrees) const {
        const auto limit = std::cos(degrees*kDegree);
        return dir[0].dot(other.dir[0]) >= limit && dir[1].dot(other.dir[1]) >= limit;
    }
};

// The last rendered geometry is enough for shadow coverage and eye-only
// redraw decisions. Never retain app draws, an action handle or a raw frame.
struct View {
    sheetplan::Head head{};
    viewmath::Mat4 clip[2];
    int w = 0, h = 0;
    Vec forward;

    bool Covers(const Pair &pair, const focus::Centres &centre, int slack = 0, bool centerOnly = false) const {
        const sheetplan::Look look(head);
        for (int e : {0,1}) {
            const auto c = focus::Project(clip[e],w,h,centre.at[e]);
            if (!c.any()) return false;
            const Vec ray = Rotate(head.pose,pair.dir[e]).unit();
            const Vec right = ray.cross(look.up).unit(), up = right.cross(ray);
            // A square around the 5 degree cone plus two degrees of
            // tracking margin. Check all corners after the crop is snapped.
            const auto inside = [&](Vec dir, bool mid) {
                const auto *m = clip[e].m;
                const Vec p = look.eye[e] + dir;
                auto row = [&](int i) { return m[i]*p.x + m[i+4]*p.y + m[i+8]*p.z + m[i+12]; };
                const double z = row(3);
                if (!(z > 0)) return false;
                auto fits = [&](int i, int n, int start, int size) {
                    const double x = (row(i)/z+1)*n*.5;
                    const int pad = focus::kFeather + focus::kGuard + slack + (mid && !centerOnly ? 128 : 0);
                    return std::isfinite(x) && (!mid || (x >= 0 && x <= n)) &&
                           (!start || x >= start+pad) && (start+size == n || x <= start+size-pad);
                };
                return fits(0,w,c.x,c.w) && fits(1,h,c.y,c.h);
            };
            if (!inside(ray,true)) return false;
            if (centerOnly) continue;
            for (int x : {-1,1}) for (int y : {-1,1})
                if (!inside(ray + (right*x+up*y)*std::tan(7*kDegree),false)) return false;
        }
        return true;
    }

    focus::Centres Aim(const Pair &pair, const std::vector<world::Draw> &draws) const {
        const sheetplan::Look look(head);
        if (!pair.Valid()) return forward;
        // Average at a common head-space depth. Averaging unit directions
        // instead biases the midpoint towards the nearer eye off axis.
        auto tangent = [&](int e) { return pair.dir[e]*(-1/pair.dir[e].z); };
        const Vec ray = Rotate(head.pose,tangent(0)+tangent(1)).unit();
        const double depth = focus::Distance(look.between,ray,draws,true);
        if (!(depth < sheetplan::kFar)) return forward;
        // Use depth only to reject implausible pairs. Every point on
        // an eye ray projects to the same pixel through its sheet window.
        const Vec hit = look.between + ray*depth;
        focus::Centres centres;
        for (int e : {0,1}) {
            const Vec d = (hit - look.eye[e]).unit();
            const Vec direction = Rotate(head.pose,pair.dir[e]);
            if (d.dot(direction) < std::cos(5*kDegree)) return forward;
            centres.at[e] = look.eye[e] + direction;
        }
        return Covers(pair,centres) ? centres : focus::Centres(forward);
    }
};
} // namespace gaze
