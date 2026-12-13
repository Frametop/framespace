// Reclaim pixels after a turn without changing the plane or following every head movement.
#pragma once

#include "fitchoice.h"
#include <limits>

namespace standing {

constexpr double kRecoveryGain = 1.6;

class Recovery {
public:
    double wake() const { return due_; }
    void Cancel() { due_ = kNever, watching_ = false; }

    // One wake per settled view, including when the app and head stop moving.
    // A failed check stays asleep until the view or visible bounds change.
    bool Due(const Plan &p, sheetplan::Pixels px, const Head &head, const Rect &rect, double now, bool closed = false) {
        const sheetplan::Look look(head);
        const double away = (look.between - p.centre).dot(p.out);
        if (px.w * px.h <= kRoomyPx || !rect.some() || kRecoveryGain * px.w * away > head.sharp * p.width) {
            Cancel();
            return false;
        }
        if (!watching_ || (look.between - eye_).norm() > .055 || look.ahead.dot(ahead_) < .99 ||
            std::max({std::abs(rect.x0 - rect_.x0), std::abs(rect.x1 - rect_.x1),
                      std::abs(rect.y0 - rect_.y0), std::abs(rect.y1 - rect_.y1)}) > .15 * away) {
            // A closed scene is stronger evidence than a panel leaving
            // the field of view. Accelerate only a stationary contraction.
            const bool stable = closed && watching_ && (look.between-eye_).norm() < .025 &&
                look.ahead.dot(ahead_) > .999 && (rect.x1-rect.x0)*(rect.y1-rect.y0) <
                    .5*(rect_.x1-rect_.x0)*(rect_.y1-rect_.y0);
            eye_ = look.between, ahead_ = look.ahead, rect_ = rect, watching_ = true;
            due_ = std::max(now + (stable ? .090 : .25), next_);
        }
        if (now < due_) return false;
        due_ = kNever;
        return true;
    }

    // The normal expansion can still happen immediately. Avoid repeatedly
    // tightening and expanding as something passes the edge of the lens.
    void Taken(double now) { Cancel(); next_ = now + kSoon; }

private:
    static constexpr double kNever = std::numeric_limits<double>::infinity();
    double due_ = kNever, next_ = 0;
    bool watching_ = false;
    Vec eye_{}, ahead_{};
    Rect rect_;
};

// After a turn the old plane's forward direction can point straight at an
// app that has left the view. Reserve space around the current view instead.
// Project everything onto the same plane, including both eyes at each turn.
inline bool Recover(Choice &result, const Plan &old, sheetplan::Pixels px, Need need, const Head &h,
                    const std::vector<world::Draw> &draws, const std::vector<screenfit::Screen> &screens, int cap) {
    const double target = kRecoveryGain * px.w / old.width;
    for (float yaw : {-.75f, .75f}) {
        const auto head = Turn(h, yaw);
        const sheetplan::Look view(head);
        for (int e = 0; e < 2; ++e) need.Take(old, view, e, sheetplan::Lens(head, e, 1), draws);
        if (!need.fits) return false;
    }
    auto p = Along(old, need, h, draws, kGrow, .25, 0);
    if (!p.any) return false;
    const auto size = sheetplan::Fit(p, h.sharp, cap);
    if (size.w / p.width < target) return false;
    const auto visible = Needed(p, h, draws);
    if (!visible.some || !visible.fits || !Within(visible.rect, p) || !Stable(p, h, draws, .75f) ||
        screenfit::Slide(p, h, draws, screens, true)) return false;
    result = {p, size, 3};
    return true;
}

}  // namespace standing
