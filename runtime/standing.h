// framespace's sheet as it stands in the room (sheetplan.h says where one would go). It's put
// where it's wanted once and left there while the head and the scenes move, so that all a new
// picture changes is the picture: SteamVR doesn't always take an overlay's place, size and
// picture in the same frame, and one that changed all of them with each picture jumped and
// flashed (user, 2026-12-10). It's stood afresh only when it no longer does. Where what's seen has
// outgrown it, it's made bigger in the plane it's in, and nothing's seen to move; another plane
// is for a change of viewpoint or a screen cutting through the picture. No SteamVR or GPU
// (the tests use it).
#pragma once

#include "recovery.h"
#include <limits>

namespace standing {

class Standing {
public:
    explicit Standing(bool fitted = false, bool tighten = true) : fitted_(fitted), tighten_(tighten) {}
    double wake() const {
        double due = std::numeric_limits<double>::infinity();
        if (fitted_ && grow_ > kGrow) due = stoodAt_ + kCalm;
        if (fitted_ && !checked_ && roomySince_ >= 0) due = std::min(due, roomySince_ + kRoomyFor);
        return std::min(due, recovery_.wake());
    }
    int arm() const { return arm_; }
    int recoveries() const { return recovered_; }

    // Where the sheet stands for this head and these things, at `seconds` (a clock's): as it
    // was, or afresh. False when there's nothing in sight to draw.
    bool Stand(const Head &h, const std::vector<world::Draw> &draws, int most, double seconds,
               const std::vector<screenfit::Screen> &screens = {}, size_t scenes = 0) {
        const bool closed = scenes > 0 && scenes < scenes_;
        scenes_ = scenes;
        bool plane = false;   // what it stands in does still
        const double since = seconds - stoodAt_;
        const bool calm = fitted_ && grow_ > kGrow && seconds >= stoodAt_ + kCalm;
        if (calm) grow_ = kGrow;
        bool shrink = false;
        Need need;
        if (plan_.any) {
            need = Needed(plan_, h, draws);
            if (!need.some) return recovery_.Cancel(), roomySince_ = -1, false;
            plane = need.fits && Faces(h);
            const int side = std::max(px_.w, px_.h);
            const double target = std::min(double(most), h.sharp * plan_.width / plan_.away * side / px_.w);
            const bool restore = (side == 2048 || (side == 1536 && most <= 2048)) && target > side + .5;
            if (plane && (side > most || restore) && Within(need.rect, plan_) &&
                !screenfit::Slide(plan_, h, draws, screens, fitted_)) {
                // Change only the sampling grid on downgrade or recovery. Preserve the physical aperture.
                const double scale = (restore ? target : most) / side;
                px_ = {std::max(1, int(std::round(px_.w * scale))), std::max(1, int(std::round(px_.h * scale)))};
                recovery_.Cancel();
                ++times_;
                return true;
            }
            if (plane && Within(need.rect, plan_) && !screenfit::Slide(plan_, h, draws, screens, fitted_)) {
                if (fitted_ && tighten_ && recovery_.Due(plan_, px_, h, need.rect, seconds, closed)) {
                    Choice tighter;
                    if (Recover(tighter, plan_, px_, need, h, draws, screens, most)) {
                        recovery_.Taken(seconds);
                        plan_ = tighter.plan, px_ = tighter.px, arm_ = tighter.arm;
                        grow_ = kGrow, stoodAt_ = seconds, roomySince_ = -1;
                        ++recovered_, ++times_;
                        return true;
                    }
                }
                if (!Roomy(need.rect, seconds) && !(calm && px_.w * px_.h > kRoomyPx)) return true;
                shrink = true, checked_ = true;
                // (it may well be as big again: what makes it so is past the edge of sight)
                const Plan less = Along(plan_, need, h, draws, grow_, kLeast);
                if (!less.any || (!fitted_ && less.width * less.height * 2 > plan_.width * plan_.height)) return roomySince_ = seconds, true;
            }
        }
        if (plan_.any && (!shrink || !fitted_)) grow_ = since < kSoon ? std::min(grow_ * 2, kGrowMost) : since > kCalm ? kGrow : grow_;
        // in the same plane for choice: whatever the picture's off by, it's as much off after as before, and nothing's seen to move
        Plan p;
        if (plane) p = Along(plan_, need, h, draws, grow_, kLeast);
        if (p.any && fitted_ && !shrink && Reorient(p, h, draws)) plane = false;
        if (!p.any) plane = false, p = sheetplan::Place(h, draws, {true, grow_, kLeast});
        if (!p.any) return false;
        // Keep this plane after the overlap ends so moving back and forth
        // across a screen edge doesn't keep changing overlays.
        const double slide = screenfit::Slide(p, h, draws, screens, fitted_);
        if (slide > 0) screenfit::Bring(p, h, slide), plane = false;
        // Freeze the 2048 control aperture for the larger sampling grid.
        // Growth needed to keep up with content in the last plane may be
        // wasted on a new one. Keep the broad plan as a fallback for turns.
        const bool burst = grow_ >= 0.8;
        const bool trial = fitted_ && tighten_ && (!plane || !burst);
        auto choice = Choose(p, h, draws, screens, burst ? kGrow : grow_, std::min(most, 2048), trial, shrink);
        // A high window and a new floor object can fit on the original
        // plane only by spreading its pixels across a large empty area.
        // Compare fitted views on a required expansion, including when
        // an app adds the geometry a few frames after opening its scene.
        if (plane && !shrink && fitted_ && tighten_ && choice.density() * 1.15 <= h.sharp) {
            const auto fresh = sheetplan::Place(h, draws, {true, kGrow, kLeast});
            if (fresh.any && fresh.out.dot(p.out) < std::cos(.26)) {
                const auto other = Choose(fresh, h, draws, screens, kGrow, std::min(most, 2048), true, false);
                const auto visible = Needed(other.plan, h, draws);
                if (other.density() >= choice.density() * 1.15 && visible.some && visible.fits &&
                    Within(visible.rect, other.plan) && Stable(other.plan, h, draws, .35f) &&
                    !screenfit::Slide(other.plan, h, draws, screens, true)) {
                    choice = other;
                    plane = false;
                    grow_ = kGrow;
                }
            }
        }
        if (shrink && fitted_) {
            const auto actual = Needed(choice.plan, h, draws);
            if (!plane || !actual.fits || !Within(actual.rect, choice.plan) ||
                screenfit::Slide(choice.plan, h, draws, screens, fitted_) || choice.plan.width * choice.plan.height * 2 > plan_.width * plan_.height)
                return roomySince_ = seconds, true;
            if (calm) ++recovered_;
        }
        px_ = choice.px, p = choice.plan, arm_ = choice.arm;
        if (most > 2048) {
            const double factor = std::min(h.sharp / choice.density(), double(most) / std::max(px_.w, px_.h));
            px_ = {int(std::round(px_.w * factor)), int(std::round(px_.h * factor))};
        }
        recovery_.Cancel();
        plan_ = p, stoodAt_ = seconds, roomySince_ = -1;
        // There need not be another app commit or head movement after this draw.
        if (fitted_ && tighten_) recovery_.Due(p, px_, h, Needed(p, h, draws).rect, seconds);
        if (!plane) from_ = sheetplan::Look(h).between - p.centre, at_ = p.centre, ++planes_;
        ++times_;
        return true;
    }
    const Plan &plan() const { return plan_; }
    sheetplan::Pixels px() const { return px_; }
    int times() const { return times_; }     // it has been stood afresh...
    int planes() const { return planes_; }   // ...and those in another plane

private:
    bool fitted_, tighten_, checked_ = false;
    int arm_ = 0, recovered_ = 0;
    // The viewer's still about where it was put to be seen from.
    bool Faces(const Head &h) const {
        const Vec now = sheetplan::Look(h).between - at_;
        // Distance to the centre can stay large while the viewer walks
        // almost through an off-centre sheet. Allow for the old face still
        // being visible during takeover. The 45 cm screen floor leaves
        // 12 cm of travel before this can fire again.
        constexpr double kRefitNear = 0.33;
        // On a long approach the image can lose most of its angular
        // resolution well before the absolute clearance limit.
        if (fitted_ && now.dot(plan_.out) < std::max(kRefitNear, 0.70 * from_.dot(plan_.out))) return false;
        const double ratio = now.norm() / from_.norm();
        return ratio >= kCloser && ratio <= kFarther && now.unit().dot(from_.unit()) >= std::cos(kRound);
    }
    // It's been far bigger than need be for long.
    bool Roomy(const Rect &need, double seconds) {
        const bool roomy = px_.w * px_.h > kRoomyPx && need.some() && (need.x1 - need.x0) * (need.y1 - need.y0) * kRoomy < plan_.width * plan_.height;
        if (!roomy) return roomySince_ = -1, false;
        if (roomySince_ < 0) roomySince_ = seconds, checked_ = false;
        return seconds >= roomySince_ + kRoomyFor;
    }

    size_t scenes_ = 0;
    Recovery recovery_;
    Plan plan_;
    sheetplan::Pixels px_;
    Vec at_, from_;            // its middle, and from there to between the eyes, when it was stood in this plane
    double stoodAt_ = -1e9, grow_ = kGrow, roomySince_ = -1;
    int times_ = 0, planes_ = 0;
};

}  // namespace standing
