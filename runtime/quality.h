// Sheet quality and the one-way live cost limit. Keep eye policy separate from GPU quality.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>

namespace quality {

enum class Mode { Baseline, Fitted, Uniform, Focus, Shadow, Gaze };
inline bool Eyes(Mode m) { return m == Mode::Shadow || m == Mode::Gaze; }
inline const char *Name(Mode m) {
    if (Eyes(m)) return m == Mode::Gaze ? "gaze" : "shadow";
    return m == Mode::Baseline ? "baseline" : m == Mode::Fitted ? "fitted" : m == Mode::Focus ? "focus" : "uniform";
}

inline bool Large(Mode m) { return m == Mode::Uniform || m == Mode::Focus || Eyes(m); }

struct Request {
    Mode mode = Mode::Baseline;
    bool specified = false;
    int side = 0;
    bool Parse(const std::string &value) {
        for (Mode m : {Mode::Baseline, Mode::Fitted, Mode::Uniform, Mode::Focus, Mode::Shadow, Mode::Gaze})
            if (value == Name(m)) return mode = m, specified = true;
        return false;
    }
    // Resolve only for live sessions. Headless plots and the projection
    // backend do not use the headset's foveation centers.
    void LiveDefault(bool sheet) {
        if (sheet && !specified) mode = Mode::Gaze, specified = true;
    }
    // A small shift toward a finer mip for tagged text. Leave the reference
    // and the projection backend unchanged.
    float textBias() const { return mode == Mode::Baseline ? 0.f : -.125f; }
    int cap(bool bench = false) const {
        const int limit = Large(mode) ? 2560 : 2048;
        return side ? std::clamp(side, bench ? 64 : 256, limit) : specified || bench ? limit : 1024;
    }
};

struct Picture {
    uint64_t id = 0;
    Mode mode = Mode::Baseline;
    bool overlap = false;
};

// One owner on the drawing thread. Never change an in-flight face or upgrade mid-session.
class Session {
public:
    Session(Request request, bool sheet) : requested(request.mode), mode(request.mode), cap(request.cap()) {
        if (Eyes(mode)) mode = Mode::Focus;
        if (mode == Mode::Focus) reason = requested == Mode::Gaze ? "SteamVR" : "head forward";
        if (!sheet && mode != Mode::Baseline) mode = Mode::Baseline, reason = "projection";
        if (!Large(mode)) cap = std::min(cap, 2048);
        if (Large(mode) && cap <= 2048) Lower("explicit cap");
    }
    void Lower(const char *why) {
        if (!Large(mode)) return;
        mode = Mode::Fitted, reason = why, cap = std::min(cap, 2048);
        pending = true;
        count_ = 0;
    }
    bool Due(double now) const { return pending || now >= wake; }
    Picture Begin(bool overlap) {
        if (overlap && !last.overlap) ++handoffs, pairLate_ = 0, counted_ = false;
        if (!overlap && last.overlap) steadyLate_ = 0;
        last = {last.id + 1, mode, overlap};
        if (++missing_ > 30) Lower("missing GPU timing");
        return last;
    }
    void Timed(Picture picture, double ms) {
        if (picture.mode != mode || !(ms > 0) || !std::isfinite(ms)) return;
        missing_ = 0;
        times_[count_++ % times_.size()] = ms;
        ++valid;
        if (picture.overlap) return;
        slow_ = ms > 1.9 ? slow_ + 1 : 0;
        if (slow_ >= 8) Lower("GPU budget");
    }
    void Presented(double now) {
        if (deadline <= 0) return;
        const bool late = now > deadline;
        deadline = 0;
        ++measured;
        if (late) ++missed;
        if (last.mode != mode) return;
        // Count startup misses, but give the predictor a bounded period
        // to converge. GPU time, disjoint and handoff guards remain active.
        if (Large(mode) && !last.overlap) {
            if (!started_) started_ = now;
            if (measured <= 24 && now - started_ < .5) return;
        }
        if (!last.overlap) {
            steadyLate_ = late ? steadyLate_ + 1 : 0;
            if (steadyLate_ >= 2) Lower("late frames");
        } else if (!counted_) {
            pairLate_ = late ? pairLate_ + 1 : 0;
            if (pairLate_ >= 2) {
                if (now - latePair_ <= 6) Lower("late handoffs");
                latePair_ = now, counted_ = true;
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
        if (requested == Mode::Focus || Eyes(requested))
            return std::string(out) + ", focus pairs " + std::to_string(pairs) + ", base only " + std::to_string(baseOnly) + ", last " + pass;
        return out;
    }
    const Mode requested;
    Mode mode;
    int cap;
    const char *reason = "direct";
    bool pending = false;
    double wake = std::numeric_limits<double>::infinity(), density = 0, deadline = 0;
    int arm = 0, recovered = 0;
    Picture last;
    uint64_t valid = 0;
    const char *pass = "direct";
    unsigned pairs = 0, baseOnly = 0;
    unsigned missed = 0, measured = 0, handoffs = 0;
private:
    std::array<double, 512> times_{};
    size_t count_ = 0;
    unsigned missing_ = 0, slow_ = 0, steadyLate_ = 0, pairLate_ = 0;
    double started_ = 0;
    double latePair_ = -10;
    bool counted_ = false;
};
}  // namespace quality
