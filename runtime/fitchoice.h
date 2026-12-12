// Sheet candidates. Only optional look-ahead can shrink. The union of both real lenses is mandatory.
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
inline Plan Along(const Plan &p, const Need &need, const Head &h, const std::vector<world::Draw> &draws, double grow, double least,
                  double w = sheetplan::kWide) {
    const sheetplan::Look look = sheetplan::Look(h).Toward(p.out * -1);
    Need all = need;
    if (w > 0) for (int e = 0; e < 2; ++e) all.Take(p, look, e, {-w, w, -w, w}, draws);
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


inline bool Within(const Rect &need, const Plan &p) {
    const double hw = p.width / 2, hh = p.height / 2;
    return !need.some() || (need.x0 >= -hw && need.x1 <= hw && need.y0 >= -hh && need.y1 <= hh);
}

// A second panel entering at a grazing angle can stretch the old plane
// beyond even a fresh sheet's full look-ahead. Only reconsider its angle
// during a required expansion. Keep the normal growth reserve for a panel
// simply getting bigger straight ahead.
inline bool Reorient(Plan &p, const Head &h, const std::vector<world::Draw> &draws) {
    const double span = std::max(p.width, p.height) / p.away;
    if (span <= 2 * sheetplan::kWide) return false;
    const Plan fresh = sheetplan::Place(h, draws, {true, kGrow, kLeast});
    constexpr double kTurn = 0.08726646;  // five degrees
    if (!fresh.any || fresh.out.dot(p.out) >= std::cos(kTurn) ||
        std::max(fresh.width, fresh.height) * 1.15 > span * fresh.away) return false;
    const auto visible = Needed(fresh, h, draws);
    if (!visible.some || !visible.fits || !Within(visible.rect, fresh)) return false;
    p = fresh;
    return true;
}

struct Choice {
    Plan plan;
    sheetplan::Pixels px;
    int arm = 0;   // broad, reduced margin, reduced look-ahead
    double density() const { return px.w * plan.away / plan.width; }
};

inline Head Turn(const Head &h, float yaw) {
    sheetplan::Pose turn;
    turn.m[0][0] = turn.m[2][2] = std::cos(yaw);
    turn.m[0][2] = std::sin(yaw);
    turn.m[2][0] = -std::sin(yaw);
    Head next = h;
    next.pose = sheetplan::Mul(h.pose, turn);
    return next;
}

// A nearby panel can grow rapidly with small head movements. Require the
// candidate to cover the same visible geometry through a head turn as well.
inline bool Stable(const Plan &p, const Head &h, const std::vector<world::Draw> &draws, float angle) {
    for (float yaw : {-angle, angle}) {
        const auto next = Turn(h, yaw);
        const auto n = Needed(p, next, draws);
        if (!n.fits || !Within(n.rect, p)) return false;
    }
    return true;
}

inline Choice Choose(Plan control, const Head &h, const std::vector<world::Draw> &draws,
                     const std::vector<screenfit::Screen> &screens, double grow, int cap, bool trial, bool shrinking) {
    auto fitted = [&](Plan p, int arm) {
        const auto px = sheetplan::Fit(p, h.sharp, cap);
        return Choice{p, px, arm};
    };
    const Choice broad = fitted(control, 0);
    if (!trial || broad.density() * 1.15 > h.sharp) return broad;
    // Use the same plane, including any correction for desktop screens.
    const Need need = Needed(control, h, draws);
    if (!need.some || !need.fits || !need.rect.some()) return broad;
    for (int arm : {1, 2}) {
        const auto p = Along(control, need, h, draws, grow, 0.25, arm == 1 ? sheetplan::kWide : 1.7);
        if (!p.any) continue;
        const Choice candidate = fitted(p, arm);
        if (candidate.density() < broad.density() * 1.15) continue;
        const Need actual = Needed(candidate.plan, h, draws);
        if (actual.some && actual.fits && Within(actual.rect, candidate.plan) &&
            !screenfit::Slide(candidate.plan, h, draws, screens, true) && Stable(candidate.plan, h, draws, shrinking ? 0.75f : 0.35f)) return candidate;
    }
    return broad;
}

}  // namespace standing
