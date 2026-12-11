// framespace's sheet as it stands in the room (sheetplan.h says where one would go). It's put
// where it's wanted once and left there while the head and the scenes move, so that all a new
// picture changes is the picture: SteamVR doesn't always take an overlay's place, size and
// picture in the same frame, and one that changed all of them with each picture jumped and
// flashed (user, 2026-12-10). It's stood afresh only when it no longer does. Where what's seen has
// outgrown it, it's made bigger in the plane it's in, and nothing's seen to move; another plane
// is for a change of viewpoint or a screen cutting through the picture. No SteamVR or GPU
// (the tests use it).
#pragma once

#include "sheetplan.h"
#include "screenfit.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace standing {

using sheetplan::Head;
using sheetplan::Plan;
using sheetplan::Rect;
using avatar::Vec;

constexpr double kLeast = 0.5;                       // tangents: room round what's seen, at least
constexpr double kGrow = 0.2, kGrowMost = 1.5;       // stood afresh, it's this much bigger than what's seen, more each time it's soon outgrown
constexpr double kSoon = 2, kCalm = 6;               // seconds
constexpr double kCloser = 0.5, kFarther = 2.2;     // the viewer this much nearer or farther than when it was stood
constexpr double kRound = 0.8;                      // radians the viewer has gone round it
constexpr double kOblique = 3;                       // half its width, in tangents, at most: past that it's seen too much from the side
constexpr double kEyeNear = 0.12;                    // metres an eye must be in front of it
constexpr double kRoomy = 4, kRoomyFor = 3;          // this many times bigger than need be, for this many seconds...
constexpr int kRoomyPx = 512 * 512;                  // ...and more than these pixels an eye

// What of a sheet is needed, in metres from its middle.
struct Need {
    Rect rect;
    bool some = false;    // something's in sight
    bool fits = true;     // and all of it can be seen through the sheet's plane
    // Takes in what's seen of things, looking this way, no more than `lens` takes in.
    void Take(const Plan &p, const sheetplan::Look &look, int e, const Rect &lens, const std::vector<world::Draw> &draws) {
        const Vec off = look.eye[e] - p.centre;
        const double before = off.dot(p.out);
        for (const world::Draw &d : draws) {
            const sheetplan::Sight s(d, look, e, lens);
            if (!s.some()) continue;
            some = true;
            if (before < kEyeNear) return void(fits = false);
            for (int i = 0; i < s.count; ++i) {
                const Vec way = look.ahead + look.right * s.at[i].x + look.up * s.at[i].y;
                const double into = -way.dot(p.out);
                if (into < 0.1) return void(fits = false);
                const Vec on = off + way * (before / into);
                rect.Take(on.dot(p.right), on.dot(p.up));
            }
        }
    }
};
inline Need Needed(const Plan &p, const Head &h, const std::vector<world::Draw> &draws) {
    Need n;
    const sheetplan::Look look(h);
    for (int e = 0; e < 2 && n.fits; ++e) n.Take(p, look, e, sheetplan::Lens(h, e, 1), draws);
    return n;
}

// A sheet in the same plane for what's seen now, `need` at least, with this much room to spare.
inline Plan Along(const Plan &p, const Need &need, const Head &h, const std::vector<world::Draw> &draws, double grow, double least) {
    constexpr double w = sheetplan::kWide;
    const sheetplan::Look look = sheetplan::Look(h).Toward(p.out * -1);
    Need all = need;
    for (int e = 0; e < 2; ++e) all.Take(p, look, e, {-w, w, -w, w}, draws);
    const Vec off = look.between - p.centre;
    const double away = off.dot(p.out), x = off.dot(p.right), y = off.dot(p.up), most = kOblique * away;
    Rect on = all.rect;
    const double gx = std::max((on.x1 - on.x0) * grow / 2, least * away), gy = std::max((on.y1 - on.y0) * grow / 2, least * away);
    on.x0 = std::min(on.x0, std::max(on.x0 - gx, x - most)), on.x1 = std::max(on.x1, std::min(on.x1 + gx, x + most));
    on.y0 = std::min(on.y0, std::max(on.y0 - gy, y - most)), on.y1 = std::max(on.y1, std::min(on.y1 + gy, y + most));
    Plan out = p;
    out.centre = p.centre + p.right * ((on.x0 + on.x1) / 2) + p.up * ((on.y0 + on.y1) / 2);
    out.width = on.x1 - on.x0, out.height = on.y1 - on.y0, out.away = away;
    out.any = all.fits && on.some() && std::max(out.width, out.height) <= 2 * kOblique * away;
    return out;
}

class Standing {
public:
    // Where the sheet stands for this head and these things, at `seconds` (a clock's): as it
    // was, or afresh. False when there's nothing in sight to draw.
    bool Stand(const Head &h, const std::vector<world::Draw> &draws, int most, double seconds,
               const std::vector<screenfit::Screen> &screens = {}) {
        bool plane = false;   // what it stands in does still
        Need need;
        if (plan_.any) {
            need = Needed(plan_, h, draws);
            if (!need.some) return false;
            plane = need.fits && Faces(h);
            if (plane && Within(need.rect, plan_) && !screenfit::Slide(plan_, h, draws, screens)) {
                if (!Roomy(need.rect, seconds)) return true;
                // (it may well be as big again: what makes it so is past the edge of sight)
                const Plan less = Along(plan_, need, h, draws, grow_, kLeast);
                if (!less.any || less.width * less.height * 2 > plan_.width * plan_.height) return roomySince_ = seconds, true;
            }
        }
        const double since = seconds - stoodAt_;
        if (plan_.any) grow_ = since < kSoon ? std::min(grow_ * 2, kGrowMost) : since > kCalm ? kGrow : grow_;
        // in the same plane for choice: whatever the picture's off by, it's as much off after as before, and nothing's seen to move
        Plan p;
        if (plane) p = Along(plan_, need, h, draws, grow_, kLeast);
        if (!p.any) plane = false, p = sheetplan::Place(h, draws, {true, grow_, kLeast});
        if (!p.any) return false;
        // Keep this plane after the overlap ends so moving back and forth
        // across a screen edge doesn't keep changing overlays.
        const double slide = screenfit::Slide(p, h, draws, screens);
        if (slide > 0) screenfit::Bring(p, h, slide), plane = false;
        px_ = sheetplan::Fit(p, h.sharp, most);
        plan_ = p, stoodAt_ = seconds, roomySince_ = -1;
        if (!plane) from_ = sheetplan::Look(h).between - p.centre, at_ = p.centre, ++planes_;
        ++times_;
        return true;
    }
    const Plan &plan() const { return plan_; }
    sheetplan::Pixels px() const { return px_; }
    int times() const { return times_; }     // it has been stood afresh...
    int planes() const { return planes_; }   // ...and those in another plane

private:
    static bool Within(const Rect &need, const Plan &p) {
        const double hw = p.width / 2, hh = p.height / 2;
        return !need.some() || (need.x0 >= -hw && need.x1 <= hw && need.y0 >= -hh && need.y1 <= hh);
    }
    // The viewer's still about where it was put to be seen from.
    bool Faces(const Head &h) const {
        const Vec now = sheetplan::Look(h).between - at_;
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
    Vec at_, from_;            // its middle, and from there to between the eyes, when it was stood in this plane
    double stoodAt_ = -1e9, grow_ = kGrow, roomySince_ = -1;
    int times_ = 0, planes_ = 0;
};

}  // namespace standing
