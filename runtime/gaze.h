// Draw-thread state. A pending fence owns exactly the revision it drew.
// A newer sample or loss of consent can still request a following picture.
#pragma once

#include "insetplan.h"
#include "eyestats.h"
#include <cstdint>
#include <string>

namespace gaze {

class Control {
public:
    explicit Control(bool steer) : steer_(steer) {}

    Stats stats;
    void Refresh(double hz) {
        if (hz >= 30 && hz <= 240) floor_ = std::clamp(4./hz,.033,.090);
    }

    void Reset(const char *why) {
        if (steeredNow_) ++revision_;
        if (good_) stats.Lost(why);
        outside_ = false, gapAt_ = 0;
        gaps_ = {}; next_ = 0;
        good_ = 0;
        active_ = steeredNow_ = frozen_ = false;
        pair_ = anchor_ = examined_ = {};
        anchorHead_ = {};
        inset_ = {};
        point_ = view_.forward;
        reason_ = why;
        last_ = anchorAt_ = interval_ = 0;
        lastHead_ = {};
    }

    void GeometryChanged() {
        if (!steeredNow_) ++revision_;  // Rebuild the projections even at rest.
        Reset("geometry changed");
        view_ = {};
    }

    void Expire(double now) {
        // A stock Frame can repeat the same reading for six 90 Hz
        // refreshes. Learn the gap between changes during acquisition.
        // Held readings never refresh last_ or lengthen the allowance.
        constexpr double longest = .090;
        const double limit = active_ ? std::clamp(interval_ + .022, floor_, longest) : longest;
        if (!good_) return;
        if (now < last_) return Reset("clock reset");
        if (now-last_ <= limit) return;
        // Stop steering immediately. A still picture may stay up through
        // a blink. Any subsequent draw uses forward until reacquired.
        if (insetMode_ && steeredNow_) {
            ++revision_;
            steeredNow_ = false;
            inset_ = {};
        }
        stats.Lost("expired");
        outside_ = false, gapAt_ = 0;
        active_ = false;
        good_ = 0;
        reason_ = "expired";
    }

    void Sample(double now, Vec head, Pair pair) {
        ++stats.reads;
        Expire(now);
        if (pair.result == Pair::Missing) { ++stats.empty; return Reset("unavailable"); }
        if (pair.result == Pair::Zero) { ++stats.zero; return Reset("zero pair"); }
        if (!pair.Valid() || !head.finite() || head.norm() < .99) { ++stats.invalid; return Reset("invalid"); }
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
        ++stats.valid;
        readAt_ = now;
        // The provider has no sample timestamp. Repeated directions
        // cannot demonstrate a fresh camera frame or reacquire tracking.
        if (pair_.Near(pair,.00001)) {
            if (now-last_ > .033 && head.dot(lastHead_) < std::cos(2*kDegree)) Reset("expired during turn");
            return;
        }
        ++stats.changed;
        if (good_) {
            gaps_[next_++ % gaps_.size()] = now-last_;
            auto sorted = gaps_;
            std::sort(sorted.begin(),sorted.end());
            // Preserve alternating fast/slow updates but ignore one outlier.
            interval_ = sorted[next_ < 4 ? 7 : 6];
        }
        last_ = now;
        lastHead_ = head;
        pair_ = pair;
        if (good_ < 3) ++good_;
        if (good_ < 3) { reason_ = "acquiring"; return; }
        active_ = true;
        reason_ = steer_ ? "tracking" : "shadow";
        if (insetMode_) {
            if (!steer_) return;
            // A stationary head still needs a new mask after an eye-only
            // glance, even when the old texture covers both new rays.
            const bool moved = !examined_.Near(pair,.6);
            const bool outside = !examined_.Near(pair,5) ||
                                 !inset::Covers(insetHead_,inset_,Converge(insetHead_,pair,fixation_),0);
            if (outside && !outside_) gapAt_ = now, ++stats.gaps;
            if (!outside) gapAt_ = 0;
            outside_ = outside;
            if (moved) ++revision_;
            return;
        }
        if (!view_.w) return;
        ++stats.measured;
        if (view_.Covers(pair,view_.forward)) ++stats.covered;
        if (!steer_) return;
        // Retain the first uncovered reading through later camera updates.
        // A correction within the core does not begin a coverage gap.
        const bool outside = !view_.Covers(pair,point_,0,true);
        if (outside && !outside_) gapAt_ = now, ++stats.gaps;
        if (!outside && outside_) gapAt_ = 0;
        outside_ = outside;
        // Reconsider an uncovered point only on real motion. A fixation
        // in empty space or on an unserviceable slant cannot cause a loop.
        if (!view_.Covers(pair,point_,narrow_ ? 0 : 8,false,narrow_ ? 3 : 7) && !examined_.Near(pair,1)) ++revision_;
    }

    bool tracking() const { return active_; }
    bool Due() const { return revision_ != published_; }
    bool Urgent() const { return active_ && outside_ && Due(); }
    double GapStart() const {
        return active_ && planned_.center && revision_ == submitted_ ? gapAt_ : 0;
    }
    void Begin(double now = 0) {
        if (active_ && now >= readAt_) stats.ReadAge(now-readAt_);
        submitted_ = revision_;
        planned_ = {};
        examined_ = {};
        steeredNow_ = false;
    }
    void Presented(double now = 0, bool detail = true) {
        published_ = submitted_;
        if (!detail || !planned_.valid) return;
        if (!active_ || revision_ != submitted_) { ++stats.stale; return; }
        if (planned_.center) outside_ = false;
        ++stats.submitted;
        stats.steered += planned_.steered;
        stats.onTarget += planned_.center;
        stats.guarded += planned_.guard;
        if (now >= planned_.at) stats.Delay(now-planned_.at);
    }

    Pair InsetRays() const { return active_ && steer_ ? pair_ : inset::Forward(); }

    // Use the actual independent overlay for scheduling. The base grid
    // can be far coarser and would mask a missed fixation.
    // `rays` are what the window was planned for: the samples aimed at
    // `fixation` metres along their mean (Converge).
    void InsetPlan(const sheetplan::Head &h, const sheetplan::Plan &p, const Pair &rays, double fixation) {
        insetMode_ = true;
        insetHead_ = h;
        inset_ = p;
        fixation_ = fixation;
        if (!active_ || !steer_) return;
        examined_ = pair_;
        steeredNow_ = p.any;
        const bool guarded = inset::Mask(h,p,rays).core() >= inset::kCore*kDegree;
        planned_ = {true,p.any,inset::Covers(h,p,rays,0),guarded,last_};
    }

    focus::Centres Choose(const View &v, const std::vector<world::Draw> &draws) {
        view_ = v;
        point_ = v.forward;
        narrow_ = false;
        steeredNow_ = false;
        if (active_ && steer_) {
            examined_ = pair_;
            if (!v.Covers(pair_,v.forward,8)) {
                ++stats.attempts;
                const auto aim = v.Aim(pair_,draws);
                point_ = aim.point;
                steeredNow_ = aim.accepted;
                narrow_ = aim.accepted && aim.narrow;
                stats.noHit += aim.noHit;
                stats.mismatch += aim.mismatch;
                stats.narrow += narrow_;
                stats.rejected += !aim.accepted;
                stats.tooTight += !aim.accepted && aim.narrow;
            }
        }
        if (active_) planned_ = {true,steeredNow_,v.Covers(pair_,point_,0,true),v.Covers(pair_,point_),last_};
        return point_;
    }

    // The outgoing plane has its own projection. It can use the same
    // fixation without replacing the incoming plan or counting a second read.
    focus::Centres Outgoing(const View &v) const {
        if (!active_ || !steer_) return v.forward;
        const sheetplan::Look look(v.head);
        focus::Centres point;
        for (int e : {0,1}) point.at[e] = look.eye[e] + Rotate(v.head.pose,pair_.dir[e]);
        return v.Covers(pair_,point,0,false,3) ? point : focus::Centres(v.forward);
    }

    std::string Status(bool detailed = true) const {
        return std::string("eyes ") + reason_ + (detailed ? stats.Report() : "");
    }

private:
    struct Plan { bool valid, steered, center, guard; double at; } planned_{};
    std::array<double,8> gaps_{};
    uint64_t next_ = 0;
    double floor_ = 4./90;
    const bool steer_;
    bool active_ = false, narrow_ = false, frozen_ = false, steeredNow_ = false;
    bool outside_ = false;
    double gapAt_ = 0, readAt_ = 0;
    int good_ = 0;
    double last_ = 0, anchorAt_ = 0, interval_ = 0;
    Pair pair_{}, anchor_{}, examined_{};
    Vec anchorHead_{}, lastHead_{};
    focus::Centres point_{};
    View view_{};
    bool insetMode_ = false;
    sheetplan::Head insetHead_{};
    sheetplan::Plan inset_{};
    double fixation_ = sheetplan::kFar;
    const char *reason_ = "waiting";
    uint64_t revision_ = 0, published_ = 0, submitted_ = 0;
};
} // namespace gaze
