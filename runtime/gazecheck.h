// Measure how far SteamVR's foveation centres land from known targets, through
// the same unprojection the server steers with (eyemath.h). Pure geometry and
// statistics: framespace-gazecheck.cpp owns the overlay and the eye reads.
#pragma once
#include "eyemath.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace gazecheck {
using gaze::Vec;
using gaze::kDegree;

// A dot fixed to the head. Positive yaw is right, positive pitch is up.
struct Target {
    const char *name;
    double yaw, pitch, metres;
};

inline const std::vector<Target> &Targets() {
    static const std::vector<Target> targets{
        {"centre", 0, 0, 1.5},        {"centre near", 0, 0, 0.6}, {"centre far", 0, 0, 5},
        {"left", -15, 0, 1.5},        {"right", 15, 0, 1.5},      {"up", 0, 12, 1.5},
        {"down", 0, -12, 1.5},        {"down left", -12, -10, 1.5}, {"up right", 12, 10, 1.5},
    };
    return targets;
}

inline Vec Point(const Target &t) {
    const double y = t.yaw * kDegree, p = t.pitch * kDegree;
    return Vec{std::sin(y) * std::cos(p), std::sin(p), -std::cos(y) * std::cos(p)} * t.metres;
}

// One eye's lens, as SteamVR reports it.
struct Eye {
    float projection[4][4];
    sheetplan::Pose toHead;
    Vec position() const { return {toHead.m[0][3], toHead.m[1][3], toHead.m[2][3]}; }
};

// How the foveation centre might be read. AsIs is what the server does.
enum Reading { AsIs, FlipY, FlipX, kReadings };
inline const char *Name(Reading r) { return r == AsIs ? "as read" : r == FlipY ? "y flipped" : "x flipped"; }

inline double Yaw(Vec v) { return std::atan2(v.x, -v.z) / kDegree; }
inline double Pitch(Vec v) { return std::asin(std::clamp(v.y, -1.0, 1.0)) / kDegree; }

struct Error {
    double yaw = 0, pitch = 0;
    bool valid = false;
};

// The signed error in degrees between the gaze ray and the ray from that eye to the target.
inline Error Measure(const Eye &eye, double ndcX, double ndcY, Reading reading, const Target &target) {
    if (reading == FlipY) ndcY = -ndcY;
    if (reading == FlipX) ndcX = -ndcX;
    const Vec gazeRay = gaze::Unproject(eye.projection, ndcX, ndcY, eye.toHead);
    if (!(gazeRay.norm() > 0.5)) return {};
    const Vec truth = (Point(target) - eye.position()).unit();
    return {Yaw(gazeRay) - Yaw(truth), Pitch(gazeRay) - Pitch(truth), true};
}

inline double Median(std::vector<double> v) {
    if (v.empty()) return 0;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

// Samples for one target, both eyes, every reading.
struct Hold {
    std::vector<double> yaw[2][kReadings], pitch[2][kReadings];
    int missing = 0;

    void Add(const Eye (&eyes)[2], const double (&ndc)[2][2], const Target &target) {
        for (int e : {0, 1})
            for (int r = 0; r < kReadings; ++r) {
                const Error err = Measure(eyes[e], ndc[e][0], ndc[e][1], Reading(r), target);
                if (!err.valid) continue;
                yaw[e][r].push_back(err.yaw);
                pitch[e][r].push_back(err.pitch);
            }
    }
    size_t Count() const { return yaw[0][AsIs].size(); }
};

struct Result {
    const Target *target;
    double yaw[2][kReadings] = {}, pitch[2][kReadings] = {};
    size_t samples = 0;
    int missing = 0;
};

inline Result Summarise(const Target &target, const Hold &hold) {
    Result r{&target};
    r.samples = hold.Count();
    r.missing = hold.missing;
    for (int e : {0, 1})
        for (int k = 0; k < kReadings; ++k) {
            r.yaw[e][k] = Median(hold.yaw[e][k]);
            r.pitch[e][k] = Median(hold.pitch[e][k]);
        }
    return r;
}

// Across targets: a constant bias is a calibration offset; what remains after
// removing it is a shape error (a flipped or scaled axis, or wrong eye geometry).
struct Fit {
    double biasYaw = 0, biasPitch = 0, total = 0, residual = 0;
    int targets = 0;
};

inline Fit FitOf(const std::vector<Result> &results, int eye, Reading reading) {
    Fit f;
    for (const auto &r : results)
        if (r.samples) {
            f.biasYaw += r.yaw[eye][reading];
            f.biasPitch += r.pitch[eye][reading];
            ++f.targets;
        }
    if (!f.targets) return f;
    f.biasYaw /= f.targets;
    f.biasPitch /= f.targets;
    for (const auto &r : results)
        if (r.samples) {
            const double y = r.yaw[eye][reading], p = r.pitch[eye][reading];
            f.total += y * y + p * p;
            f.residual += (y - f.biasYaw) * (y - f.biasYaw) + (p - f.biasPitch) * (p - f.biasPitch);
        }
    f.total = std::sqrt(f.total / f.targets);
    f.residual = std::sqrt(f.residual / f.targets);
    return f;
}

inline Reading Best(const std::vector<Result> &results) {
    Reading best = AsIs;
    double lowest = 1e9;
    for (int k = 0; k < kReadings; ++k) {
        const double score = FitOf(results, 0, Reading(k)).residual + FitOf(results, 1, Reading(k)).residual;
        if (score < lowest - 1e-9) lowest = score, best = Reading(k);
    }
    return best;
}

inline std::string Report(const std::vector<Result> &results) {
    std::string out;
    char line[256];
    out += "per target, as read (degrees, + is right/up of the dot): left eye yaw/pitch, right eye yaw/pitch, samples\n";
    for (const auto &r : results) {
        std::snprintf(line, sizeof line, "  %-12s L %+6.2f %+6.2f   R %+6.2f %+6.2f   %zu%s\n", r.target->name,
                      r.yaw[0][AsIs], r.pitch[0][AsIs], r.yaw[1][AsIs], r.pitch[1][AsIs], r.samples,
                      r.missing ? (" (" + std::to_string(r.missing) + " missing)").c_str() : "");
        out += line;
    }
    out += "fit per reading: bias yaw/pitch, total RMS, RMS after removing the bias\n";
    for (int k = 0; k < kReadings; ++k)
        for (int e : {0, 1}) {
            const Fit f = FitOf(results, e, Reading(k));
            std::snprintf(line, sizeof line, "  %-9s %s  bias %+6.2f %+6.2f   total %5.2f   residual %5.2f\n",
                          Name(Reading(k)), e ? "R" : "L", f.biasYaw, f.biasPitch, f.total, f.residual);
            out += line;
        }
    out += std::string("best reading: ") + Name(Best(results)) + "\n";
    return out;
}

} // namespace gazecheck
