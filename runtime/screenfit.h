// SteamVR compares the sheet with a desktop screen as two flat surfaces. Find where a
// screen would cut through things in front of it, even with the sheet at a slant.
#pragma once

#include "sheetplan.h"

namespace screenfit {

using avatar::Vec;
using sheetplan::Plan;

struct Screen {
    Vec centre, right, up, out;
    double width, height;
};

constexpr double kMargin = 0.02;   // metres of clearance before moving
constexpr double kSpare = 0.10;    // leave room for head motion after moving
constexpr double kFloor = 0.45;    // don't bring a grazing plane right up to the eyes

// The overlap is a rectangle in the desktop screen's perspective. Reject it
// only when its four rays are outside the same lens edge. Leave extra room
// for a turn while the spare overlay becomes visible.
inline bool InView(const sheetplan::Look &view, const sheetplan::Rect &lens, const sheetplan::Look &screen,
                   const sheetplan::Rect &box) {
    auto outside = [&](Vec normal) {
        const double u = normal.dot(screen.right), v = normal.dot(screen.up);
        return normal.dot(screen.ahead) + u * (u > 0 ? box.x1 : box.x0) + v * (v > 0 ? box.y1 : box.y0) < 0;
    };
    return !outside(view.right - view.ahead * lens.x0) && !outside(view.ahead * lens.x1 - view.right) &&
           !outside(view.up - view.ahead * lens.y0) && !outside(view.ahead * lens.y1 - view.up);
}

// Metres to slide the sheet toward the viewer. Project each bounding box onto the
// screen from each eye. The signed distance to the sheet is linear across that
// rectangle, so just its extreme corner matters.
inline double Slide(const Plan &p, const sheetplan::Head &h, const std::vector<world::Draw> &draws,
                    const std::vector<Screen> &screens, bool fitted = false) {
    if (screens.empty()) return 0;
    const sheetplan::Look view(h);
    auto look = view;
    double shift = 0;
    for (const Screen &s : screens) {
        const double x = s.right.dot(p.out), y = s.up.dot(p.out), z = (s.centre - p.centre).dot(p.out);
        if (z + (std::abs(x) * s.width + std::abs(y) * s.height) / 2 < -kMargin) continue;
        look.right = s.right, look.up = s.up, look.ahead = s.out * -1;
        for (int e = 0; e < 2; ++e) {
            const Vec to = s.centre - look.eye[e];
            const double depth = to.dot(look.ahead);
            if (depth <= sheetplan::kClip) continue;
            const double cx = to.dot(s.right), cy = to.dot(s.up);
            const sheetplan::Rect lens{(cx - s.width / 2) / depth, (cx + s.width / 2) / depth,
                                       (cy - s.height / 2) / depth, (cy + s.height / 2) / depth};
            const auto field = sheetplan::Lens(h, e, 1.15);
            for (const auto &d : draws) {
                const sheetplan::Sight sight(d, look, e, lens);
                if (!sight.some() || sight.nearest >= depth) continue;
                if (fitted && !InView(view, field, look, sight.box)) continue;
                const double u = (x > 0 ? sight.box.x1 : sight.box.x0) * depth - cx;
                const double v = (y > 0 ? sight.box.y1 : sight.box.y0) * depth - cy;
                shift = std::max(shift, z + u * x + v * y + kMargin);
            }
        }
    }
    const double room = (look.between - p.centre).dot(p.out) - kFloor;
    // At the limit, wait for some room again. Otherwise each millimetre the
    // viewer steps back starts another overlay change.
    return shift > 0 && room >= kSpare / 2 ? std::min(shift + kSpare, room) : 0;
}

// Project the whole old rectangle onto a parallel plane from each eye.
// Keep its spare room even if the sheet was already at the size limit.
inline void Bring(Plan &p, const sheetplan::Head &h, double slide) {
    const sheetplan::Look look(h);
    sheetplan::Rect on;
    for (const Vec &eye : look.eye) {
        const Vec off = eye - p.centre;
        const double fraction = slide / off.dot(p.out);
        const double x = off.dot(p.right) * fraction, y = off.dot(p.up) * fraction;
        const double w = p.width * (1 - fraction) / 2, height = p.height * (1 - fraction) / 2;
        on.Take(x - w, y - height), on.Take(x + w, y + height);
    }
    p.centre = p.centre + p.out * slide + p.right * ((on.x0 + on.x1) / 2) + p.up * ((on.y0 + on.y1) / 2);
    p.width = on.x1 - on.x0, p.height = on.y1 - on.y0;
    p.away = (look.between - p.centre).dot(p.out);
}

}  // namespace screenfit
