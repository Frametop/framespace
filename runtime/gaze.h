// Draw-thread state. A pending fence owns exactly the revision it drew.
// A newer sample or loss of consent can still request a following picture.
#pragma once

#include "eyemath.h"
#include <cstdint>
#include <string>

namespace gaze {

class Control {
public:
    explicit Control(bool steer) : steer_(steer) {}

    void Reset(const char *why) {
        if (steeredNow_) ++revision_;
        if (good_) ++losses_;
        good_ = 0;
        active_ = steeredNow_ = frozen_ = false;
        pair_ = anchor_ = examined_ = {};
        anchorHead_ = {};
        point_ = view_.forward;
        reason_ = why;
        last_ = anchorAt_ = interval_ = 0;
        lastHead_ = {};
    }

    void Expire(double now) {
        // A stock Frame can repeat the same reading for six 90 Hz
        // refreshes. Learn the gap between changes during acquisition.
        // Held readings never refresh last_ or lengthen the allowance.
        constexpr double longest = .090;
        const double limit = active_ ? std::clamp(interval_ + .022, .033, longest) : longest;
        if (good_ && (now < last_ || now-last_ > limit)) Reset("expired");
    }

    void Sample(double now, Vec head, Pair pair) {
        ++reads_;
        Expire(now);
        if (!pair.Valid() || !head.finite() || head.norm() < .99) return Reset("invalid");
        if (!anchor_.Near(pair,.01)) {
            anchor_ = pair, anchorHead_ = head, anchorAt_ = now;
            frozen_ = false;
        } else if (now-anchorAt_ >= .1 && head.dot(anchorHead_) < std::cos(2*kDegree)) {
            frozen_ = true;
        }
        if (frozen_) {
            // Keep only the suspect directions until they actually change.
            const Pair suspect = anchor_;
            Reset("frozen");
            anchor_ = suspect;
            frozen_ = true;
            return;
        }
        ++valid_;
        // The provider has no sample timestamp. Repeated directions
        // cannot demonstrate a fresh camera frame or reacquire tracking.
        if (pair_.Near(pair,.00001)) {
            if (now-last_ > .033 && head.dot(lastHead_) < std::cos(2*kDegree)) Reset("expired during turn");
            return;
        }
        ++changed_;
        if (good_) interval_ = now-last_;
        last_ = now;
        lastHead_ = head;
        pair_ = pair;
        if (good_ < 3) ++good_;
        if (good_ < 3) { reason_ = "acquiring"; return; }
        active_ = true;
        reason_ = steer_ ? "tracking" : "shadow";
        if (!view_.w) return;
        ++measured_;
        if (view_.Covers(pair,view_.forward)) ++covered_;
        if (!steer_) return;
        // Reconsider an uncovered point only on real motion. A fixation
        // in empty space or on an unserviceable slant cannot cause a loop.
        if (!view_.Covers(pair,point_,8) && !examined_.Near(pair,1)) ++revision_;
    }

    bool tracking() const { return active_; }
    bool Due() const { return revision_ != published_; }
    void Begin() { submitted_ = revision_; }
    void Presented() { published_ = submitted_; }

    focus::Centres Choose(const View &v, const std::vector<world::Draw> &draws) {
        view_ = v;
        point_ = v.forward;
        steeredNow_ = false;
        if (active_ && steer_) {
            examined_ = pair_;
            if (!v.Covers(pair_,v.forward,8)) {
                point_ = v.Aim(pair_,draws);
                if ((point_.at[0]-v.forward).norm() > 1e-6 || (point_.at[1]-v.forward).norm() > 1e-6) ++steered_, steeredNow_ = true;
            }
        }
        return point_;
    }

    std::string Status() const {
        return std::string("eyes ") + reason_ + ", valid " + std::to_string(valid_) + "/" + std::to_string(reads_) +
               ", changed " + std::to_string(changed_) + ", head coverage " + std::to_string(covered_) + "/" + std::to_string(measured_) +
               ", steered draws " + std::to_string(steered_) + ", losses " + std::to_string(losses_);
    }

private:
    const bool steer_;
    bool active_ = false, frozen_ = false, steeredNow_ = false;
    int good_ = 0;
    double last_ = 0, anchorAt_ = 0, interval_ = 0;
    Pair pair_{}, anchor_{}, examined_{};
    Vec anchorHead_{}, lastHead_{};
    focus::Centres point_{};
    View view_{};
    const char *reason_ = "waiting";
    uint64_t revision_ = 0, published_ = 0, submitted_ = 0;
    uint64_t reads_ = 0, changed_ = 0, valid_ = 0, measured_ = 0, covered_ = 0, steered_ = 0, losses_ = 0;
};
} // namespace gaze
