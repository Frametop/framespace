// ft-space's sheet as it stands in the room (sheetplan.h says where one would go). It's put
// where it's wanted once and left there while the head and the scenes move, so that all a new
// picture changes is the picture: SteamVR doesn't always take an overlay's place, size and
// picture in the same frame, and one that changed all of them with each picture jumped and
// flashed (user, 2026-12-10). It's stood afresh only when it no longer does: what's seen has
// outgrown it, or the viewer has gone nearer, farther or round it. Header only, no SteamVR or
// GPU (the tests use it).
#pragma once

#include "sheetplan.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace standing {

using sheetplan::Head;
using sheetplan::Plan;
using sheetplan::Rect;
using avatar::Vec;

constexpr double kLens = 1.4;                        // stood afresh, it takes in this much past the lenses: room to turn the head
constexpr double kGrow = 0.2, kGrowMost = 1.5;       // ...and is this much bigger than what's seen, more each time it's soon outgrown
constexpr double kSoon = 2, kCalm = 6;               // seconds
constexpr double kCloser = 0.7, kFarther = 1.45;     // the viewer this much nearer or farther than when it was stood
constexpr double kRound = 0.45;                      // radians the viewer has gone round it
constexpr double kEyeNear = 0.12;                    // metres an eye must be in front of it
constexpr double kRoomy = 4, kRoomyFor = 3;          // this many times bigger than need be, for this many seconds...
constexpr int kRoomyPx = 512 * 512;                  // ...and more than these pixels an eye

// What of a sheet is needed, in metres from its middle.
struct Need {
    Rect rect;
    bool some = false;    // something's in sight
    bool fits = true;     // and all of it can be seen through the sheet's plane
};
inline Need Needed(const Plan &p, const Head &h, const std::vector<world::Draw> &draws) {
    Need n;
    const sheetplan::Look look(h);
    for (const world::Draw &d : draws)
        for (int e = 0; e < 2; ++e) {
            const sheetplan::Sight s(d, look, e, sheetplan::Lens(h, e, 1));
            if (!s.some()) continue;
            n.some = true;
            const Vec off = look.eye[e] - p.centre;
            const double before = off.dot(p.out);
            if (before < kEyeNear) return n.fits = false, n;
            for (int i = 0; i < s.count; ++i) {
                const Vec way = look.ahead + look.right * s.at[i].x + look.up * s.at[i].y;
                const double into = -way.dot(p.out);
                if (into < 0.1) return n.fits = false, n;
                const Vec on = off + way * (before / into);
                n.rect.Take(on.dot(p.right), on.dot(p.up));
            }
        }
    return n;
}

class Standing {
public:
    // Where the sheet stands for this head and these things, at `seconds` (a clock's): as it
    // was, or afresh. False when there's nothing in sight to draw.
    bool Stand(const Head &h, const std::vector<world::Draw> &draws, int most, double seconds) {
        if (plan_.any) {
            const Need n = Needed(plan_, h, draws);
            if (!n.some) return false;
            if (n.fits && Serves(n.rect, h)) {
                if (!Roomy(n.rect, seconds)) return true;
                // (it may well be as big again: what makes it so is past the edge of sight)
                const Plan less = Wanted(h, draws);
                if (!less.any || less.width * less.height * 2 > plan_.width * plan_.height) return roomySince_ = seconds, true;
            }
        }
        const double since = seconds - stoodAt_;
        if (plan_.any) grow_ = since < kSoon ? std::min(grow_ * 2, kGrowMost) : since > kCalm ? kGrow : grow_;
        Plan p = Wanted(h, draws);
        if (!p.any) return false;
        px_ = sheetplan::Fit(p, h.sharp, most);
        plan_ = p, stoodAt_ = seconds, roomySince_ = -1;
        from_ = sheetplan::Look(h).between - p.centre;
        ++times_;
        return true;
    }
    const Plan &plan() const { return plan_; }
    sheetplan::Pixels px() const { return px_; }
    int times() const { return times_; }   // it has been stood afresh

private:
    Plan Wanted(const Head &h, const std::vector<world::Draw> &draws) const {
        return sheetplan::Place(h, draws, {kLens, grow_});
    }
    static bool Within(const Rect &need, const Plan &p) {
        const double hw = p.width / 2, hh = p.height / 2;
        return !need.some() || (need.x0 >= -hw && need.x1 <= hw && need.y0 >= -hh && need.y1 <= hh);
    }
    bool Serves(const Rect &need, const Head &h) const {
        if (!Within(need, plan_)) return false;
        const Vec now = sheetplan::Look(h).between - plan_.centre;
        const double ratio = now.norm() / from_.norm();
        return ratio >= kCloser && ratio <= kFarther && now.unit().dot(from_.unit()) >= std::cos(kRound);
    }
    // It's been far bigger than need be for long.
    bool Roomy(const Rect &need, double seconds) {
        const bool roomy = px_.w * px_.h > kRoomyPx && need.some() && (need.x1 - need.x0) * (need.y1 - need.y0) * kRoomy < plan_.width * plan_.height;
        if (!roomy) return roomySince_ = -1, false;
        if (roomySince_ < 0) roomySince_ = seconds;
        return seconds - roomySince_ >= kRoomyFor;
    }

    Plan plan_;
    sheetplan::Pixels px_;
    Vec from_;                 // from its middle to between the eyes, when it was stood
    double stoodAt_ = -1e9, grow_ = kGrow, roomySince_ = -1;
    int times_ = 0;
};

}  // namespace standing
