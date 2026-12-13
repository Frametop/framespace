// Sheet quality and live cost limits. Keep eye policy separate from GPU quality.
#pragma once

#include "framebudget.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>

namespace quality {

enum class Mode { Baseline, Fitted, Uniform, Focus, Shadow, Gaze, Inset, InsetHead };
inline bool Inset(Mode m) { return m == Mode::Inset || m == Mode::InsetHead; }
inline bool Steer(Mode m) { return m == Mode::Gaze || m == Mode::Inset; }
inline bool Eyes(Mode m) { return m == Mode::Shadow || Steer(m); }
inline const char *Name(Mode m) {
    if (Inset(m)) return m == Mode::Inset ? "inset" : "inset-head";
    if (Eyes(m)) return m == Mode::Gaze ? "gaze" : "shadow";
    return m == Mode::Baseline ? "baseline" : m == Mode::Fitted ? "fitted" : m == Mode::Focus ? "focus" : "uniform";
}

inline bool Large(Mode m) { return m == Mode::Uniform || m == Mode::Focus || Eyes(m); }

struct Request {
    Mode mode = Mode::Baseline;
    bool specified = false;
    int side = 0;
    bool debugInset = false;
    bool Parse(const std::string &value) {
        for (Mode m : {Mode::Baseline, Mode::Fitted, Mode::Uniform, Mode::Focus, Mode::Shadow, Mode::Gaze, Mode::Inset, Mode::InsetHead})
            if (value == Name(m)) return mode = m, specified = true;
        return false;
    }
    // Resolve only for live sessions. Headless plots and the projection
    // backend do not use the headset's foveation centers.
    void LiveDefault(bool sheet) {
        // Keep explicit size controls on the single-sheet path.
        if (sheet && !specified) mode = side ? Mode::Gaze : Mode::Inset, specified = true;
    }
    // A small shift toward a finer mip for tagged text. Leave the reference
    // and the projection backend unchanged.
    float textBias() const { return mode == Mode::Baseline ? 0.f : -.125f; }
    int cap(bool bench = false) const {
        const int limit = !Inset(mode) && Large(mode) ? 2560 : 2048;
        return side ? std::clamp(side, bench ? 64 : 256, limit) : specified || bench ? limit : 1024;
    }
};

// Modest apertures can use the existing full-resolution MSAA target.
// Keep them on the GPU and deadline budgets above 2048.
constexpr int kDirectSide = 2304;

struct Picture {
    uint64_t id = 0;
    Mode mode = Mode::Baseline;
    bool overlap = false, large = true;
};

// One owner on the drawing thread. Retry only with the original verified buffers between pictures.
class Session {
public:
    Session(Request request, bool sheet) : requested(request.mode), debugInset(request.debugInset), mode(request.mode), cap(request.cap()), ceiling_(cap) {
        if (Eyes(mode) || Inset(mode)) mode = Mode::Focus;
        if (mode == Mode::Focus) reason = Steer(requested) ? "SteamVR" : "head forward";
        if (!sheet && mode != Mode::Baseline) mode = Mode::Baseline, reason = "projection";
        if (!Large(mode)) cap = std::min(cap, 2048);
        if (Large(mode) && cap <= 2048 && !Inset(requested)) Lower("explicit cap");
    }
    bool inset() const { return Inset(requested) && mode == Mode::Focus; }
    bool retrying() const { return retry_; }
    // Small views already near the density target can use the base alone.
    bool Split(int side) const {
        if (inset()) return insetUseful;
        return mode == Mode::Focus && (side > kDirectSide || (retry_ && side >= 2048));
    }
    // Both faces can share the atlas sequentially. After two consecutive
    // misses shed the extra work for the rest of this transition only.
    bool Detail(bool dual) const { return mode == Mode::Focus && (!dual || !shed_); }
    // A failed allocation, render, timing source or overlay is terminal.
    void Lower(const char *why) {
        retry_ = false;
        if (!Large(mode)) return;
        mode = Mode::Fitted, reason = why, cap = std::min(cap, 2048);
        pending = true;
        ResetBudget();
    }
    // Called only on a visible, settled sheet, outside a draw or handoff.
    void Retry(double now) {
        if (!retry_ || !budget_.Healthy() || missing_ > 4) return;
        if (now < retryAt_) return;
        // Climb one step at a time after a severe overload.
        retry_ = mode == Mode::Fitted;
        cap = retry_ ? reduced() : ceiling_;
        mode = Mode::Focus;
        reason = retry_ ? "reduced retry" : "retry";
        retryAt_ = now + 10;
        pending = true;
        ++retries;
        ResetBudget();
    }
    bool Due(double now) const { return pending || now >= wake; }
    Picture Begin(bool overlap, bool large = true) {
        if (overlap && !last.overlap) ++handoffs, pairLate_ = 0, counted_ = shed_ = false;
        if (overlap || (!large && mode != Mode::Fitted)) budget_.Break();
        last = {last.id + 1, mode, overlap, large};
        if (++missing_ > 30) Lower("missing GPU timing");
        return last;
    }
    void Timed(Picture picture, double ms) {
        if (picture.id < first_ || picture.mode != mode || !(ms > 0) || !std::isfinite(ms)) return;
        missing_ = 0;
        if (!picture.overlap) times_[count_++ % times_.size()] = ms;
        ++valid;
        if (picture.overlap || (mode == Mode::Focus && !picture.large)) return;
        if (retry_) {
            budget_.Cost(ms);
            if (mode == Mode::Focus && picture.large && budget_.severe >= 6) Pause("GPU overload", lastAt_);
        } else if (Large(mode) && picture.large && budget_.Cost(ms)) Pause("GPU budget", lastAt_);
    }
    void Presented(double now) {
        if (deadline <= 0) return;
        const bool late = now > deadline;
        deadline = 0;
        ++measured;
        if (late) ++missed;
        if (last.id < first_ || last.mode != mode) return;
        if (lastAt_ && now - lastAt_ > .25) budget_.Break();
        lastAt_ = now;
        if (mode == Mode::Focus && !last.large) return;
        if (last.overlap && !counted_) {
            pairLate_ = late ? pairLate_ + 1 : 0;
            if (pairLate_ >= 2) shed_ = true;
        }
        if (retry_) {
            if (!last.overlap) {
                budget_.misses.Add(late);
                if (mode == Mode::Focus && last.large && budget_.Overloaded()) Pause("sustained misses", now);
            }
            return;
        }
        if (!Large(mode) || !last.large) return;
        if (!last.overlap) {
            if (budget_.Late(late)) Pause("late frames", now);
        } else if (!counted_) {
            if (pairLate_ >= 2) {
                // Each overlap draws two faces. Do not penalize a quick
                // turn out and back as two independent overload episodes.
                if (now - olderPair_ <= 6) Pause("late handoffs", now);
                else olderPair_ = latePair_, latePair_ = now, counted_ = true;
            }
        }
    }
    std::string Status() const {
        auto sorted = times_;
        const auto n = std::min(count_, sorted.size());
        std::sort(sorted.begin(), sorted.begin() + n);
        auto pct = [&](int p) { return n ? sorted[(n * p - 1) / 100] : 0.; };
        char out[320];
        std::snprintf(out, sizeof out, "quality %s/%s cap %d (%s), %.0f px/tan, fit %d, %u handoffs, %d recoveries, GPU p50/95/99 %.2f/%.2f/%.2f ms (%zu recent, %llu/%llu timed), late %u/%u",
                      Name(requested), Name(mode), cap, reason, density, arm, handoffs, recovered, pct(50), pct(95), pct(99), n,
                      (unsigned long long)valid, (unsigned long long)last.id, missed, measured);
        if (Inset(requested))
            return std::string(out) + ", inset pairs " + std::to_string(pairs) + ", last " + pass +
                ", local px/rad " + std::to_string(insetDensity) + ", relocations " + std::to_string(recentered) +
                (debugInset ? ", debug inset" : "");
        if (requested == Mode::Focus || Eyes(requested))
            return std::string(out) + ", native text pairs " + std::to_string(textPairs) + ", focus pairs " + std::to_string(pairs) + ", base only " + std::to_string(baseOnly) +
                ", overlap detail/base " + std::to_string(overlapDetail) + "/" + std::to_string(overlapBase) + ", last " + pass +
                ", recentered " + std::to_string(recentered) + ", retries " + std::to_string(retries) + (retry_ ? " pending" : "");
        return out;
    }
    const Mode requested;
    const bool debugInset;
    Mode mode;
    int cap;
    const char *reason = "direct";
    bool pending = false, insetUseful = true;
    double wake = std::numeric_limits<double>::infinity(), density = 0, deadline = 0;
    int arm = 0, recovered = 0, insetDensity = 0;
    Picture last;
    uint64_t valid = 0;
    const char *pass = "direct";
    bool incomingVisible = true;
    unsigned overlapDetail = 0, overlapBase = 0;
    unsigned pairs = 0, textPairs = 0, baseOnly = 0, recentered = 0;
    unsigned missed = 0, measured = 0, handoffs = 0;
private:
    std::array<double, 512> times_{};
    size_t count_ = 0;
    void ResetBudget() {
        first_ = last.id + 1;
        budget_ = {};
        count_ = missing_ = pairLate_ = 0;
        olderPair_ = latePair_ = -10;
        counted_ = false;
    }
    int reduced() const { return Inset(requested) ? std::min(ceiling_,1536) : 2048; }
    void Pause(const char *why, double now) {
        if (mode != Mode::Focus) return Lower(why);
        // The stereo targets are still valid. First reduce
        // peripheral cost. Drop the detail pass only on severe overload.
        if (retry_) Lower(why);
        else {
            cap = reduced();
            reason = why;
            pending = true;
            ResetBudget();
        }
        retry_ = true;
        retryAt_ = now + std::min(120., 10. * (1u << std::min(4u,retries)));
    }
    const int ceiling_;
    FrameBudget budget_;
    uint64_t first_ = 0;
    unsigned missing_ = 0, pairLate_ = 0, retries = 0;
    double lastAt_ = 0, olderPair_ = -10, latePair_ = -10, retryAt_ = 0;
    bool counted_ = false, shed_ = false, retry_ = false;
};
}  // namespace quality
