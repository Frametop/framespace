// Draw-thread aggregates only. Samples, gaze targets and individual times
// must never be part of status, traces, or the SDK protocol.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace gaze {
struct Stats {
    uint64_t reads = 0, slow = 0, empty = 0, zero = 0, invalid = 0, valid = 0, changed = 0;
    uint64_t measured = 0, covered = 0, attempts = 0, rejected = 0, steered = 0;
    uint64_t noHit = 0, mismatch = 0, narrow = 0, tooTight = 0;
    uint64_t submitted = 0, onTarget = 0, guarded = 0, stale = 0;
    enum Event { Universe, Seated, Standing, Ipd, Scene, Dashboard, Doff, Count };
    std::array<uint64_t,Count> events{};
    uint64_t clearScene = 0;
    uint64_t gaps = 0, priority = 0, transition = 0, deferred = 0;
    std::array<uint64_t,4> readAge{};
    void ReadAge(double s) { ++readAge[s <= .001 ? 0 : s <= .005 ? 1 : s <= .011 ? 2 : 3]; }
    double eligible = 0, tracked = 0;
    std::array<uint64_t,5> delays{};
    static constexpr std::string_view reasons[] = {
        "expired", "expired during turn", "frozen", "invalid", "slow source",
        "inactive", "scene changed", "paused", "away", "no consent",
        "SteamVR permission unavailable", "clock reset", "presence gap",
        "hidden", "handoff", "direct", "unavailable", "zero pair", "geometry changed"
    };
    std::array<uint64_t,std::size(reasons)+1> losses{};
    void Lost(std::string_view why) {
        size_t i = 0;
        while (i < std::size(reasons) && reasons[i] != why) ++i;
        ++losses[i];
    }
    void Delay(double s) {
        ++delays[s <= .011 ? 0 : s <= .022 ? 1 : s <= .025 ? 2 : s <= .050 ? 3 : 4];
    }
    std::string Report() const {
        using std::to_string;
        std::string out = ", valid " + to_string(valid) + "/" + to_string(reads) +
            ", slow/false/zero/invalid " + to_string(slow)+"/"+to_string(empty)+"/"+to_string(zero)+"/"+to_string(invalid) +
            ", changed " + to_string(changed) + ", head coverage " + to_string(covered) + "/" + to_string(measured) +
            ", eligible/tracked ms " + to_string(int64_t(eligible*1000))+"/"+to_string(int64_t(tracked*1000)) +
            ", aimed/rejected " + to_string(attempts)+"/"+to_string(rejected) +
            ", accepted gap/depth/narrow " + to_string(noHit)+"/"+to_string(mismatch)+"/"+to_string(narrow) +
            ", margin rejected " + to_string(tooTight) +
            ", submitted stereo/steered/center/guard " + to_string(submitted)+"/"+to_string(steered)+"/"+to_string(onTarget)+"/"+to_string(guarded) +
            ", superseded " + to_string(stale) + ", age ms <=11/22/25/50/over";
        for (auto n : delays) out += " " + to_string(n);
        out += ", gaps/priority/transition/deferred " + to_string(gaps)+"/"+to_string(priority)+"/"+to_string(transition)+"/"+to_string(deferred);
        out += ", read to draw ms <=1/5/11/over";
        for (auto n : readAge) out += " " + to_string(n);
        out += ", events universe/seated/standing/ipd/scene/dashboard/doff";
        for (auto n : events) out += " " + to_string(n);
        out += ", scene clear " + to_string(clearScene) + ", losses";
        for (size_t i=0; i<losses.size(); ++i)
            if (losses[i]) out += " " + std::string(i<std::size(reasons) ? reasons[i] : "other") + "=" + to_string(losses[i]);
        return out;
    }
};
} // namespace gaze
