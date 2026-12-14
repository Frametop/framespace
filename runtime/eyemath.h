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

// Back from the room into the pose's own axes.
inline Vec Unrotate(const sheetplan::Pose &p, Vec v) {
    auto col = [&](int j) { return p.m[0][j]*v.x + p.m[1][j]*v.y + p.m[2][j]*v.z; };
    return {col(0),col(1),col(2)};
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

// SteamVR draws one gaze direction into both lenses: its two rays come out
// parallel whatever the eyes converge on. On one Frame (fs-gazecheck) the
// right eye's error minus the left's matched the true convergence at 0.6, 1.5
// and 5 m. Read as two fixations, each eye's detail lands outward by half the
// convergence, 3 to 4 degrees on something held in the hand. Aim both eyes at
// one point at `metres` along their mean instead.
constexpr double kNearestFixation = .25;   // about 15 degrees of convergence

inline Vec Mean(const Pair &pair) { return (pair.dir[0] + pair.dir[1]).unit(); }

inline Pair Converge(const sheetplan::Head &h, const Pair &pair, double metres) {
    if (!pair.Valid() || !(metres < sheetplan::kFar)) return pair;
    const sheetplan::Look look(h);
    const Vec at = look.between + Rotate(h.pose,Mean(pair))*std::max(metres,kNearestFixation);
    Pair aimed = pair;
    for (int e : {0,1}) aimed.dir[e] = Unrotate(h.pose,at-look.eye[e]).unit();
    return aimed.Valid() ? aimed : pair;
}

// The last rendered geometry is enough for shadow coverage and eye-only
// redraw decisions. Never retain app draws, an action handle or a raw frame.
struct View {
    sheetplan::Head head{};
    viewmath::Mat4 clip[2];
    int w = 0, h = 0;
    Vec forward;

    bool Covers(const Pair &pair, const focus::Centres &centre, int slack = 0, bool centerOnly = false, int degrees = 7) const {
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
                    const int pad = focus::kFeather + focus::kGuard + slack + (mid && !centerOnly ?
                        128 + (i == 0 ? (focus::kTileWidth-focus::kTileHeight)/2 : 0) : 0);
                    return std::isfinite(x) && (!mid || (x >= 0 && x <= n)) &&
                           (!start || x >= start+pad) && (start+size == n || x <= start+size-pad);
                };
                return fits(0,w,c.x,c.w) && fits(1,h,c.y,c.h);
            };
            if (!inside(ray,true)) return false;
            if (centerOnly) continue;
            for (int x : {-1,1}) for (int y : {-1,1})
                if (!inside(ray + (right*x+up*y)*std::tan(degrees*kDegree),false)) return false;
        }
        return true;
    }

    struct AimResult {
        focus::Centres point;
        bool accepted = false, narrow = false, noHit = false, mismatch = false;
    };

    AimResult Aim(const Pair &pair, const std::vector<world::Draw> &draws) const {
        AimResult result{forward};
        if (!pair.Valid() || draws.empty()) return result;
        const sheetplan::Look look(head);
        focus::Centres centres;
        for (int e : {0,1}) centres.at[e] = look.eye[e] + Rotate(head.pose,pair.dir[e]);
        // A crop selects samples only. Depth, scene clipping and interaction
        // stay with the original draws even over a gap between app boxes.
        if (!Covers(pair,centres,0,true)) return result;
        result.narrow = !Covers(pair,centres);
        if (result.narrow && !Covers(pair,centres,0,false,3)) return result;
        result.point = centres;
        result.accepted = true;

        // Count the old midpoint vetoes separately to quantify recovered detail.
        auto tangent = [&](int e) { return pair.dir[e]*(-1/pair.dir[e].z); };
        const Vec ray = Rotate(head.pose,tangent(0)+tangent(1)).unit();
        const double depth = focus::Distance(look.between,ray,draws,true);
        result.noHit = !(depth < sheetplan::kFar);
        if (!result.noHit) for (int e : {0,1}) {
            const Vec d = (look.between + ray*depth - look.eye[e]).unit();
            if (d.dot(centres.at[e]-look.eye[e]) < std::cos(5*kDegree)) result.mismatch = true;
        }
        return result;
    }
};
} // namespace gaze
