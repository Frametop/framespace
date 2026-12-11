// The wearer's hands held steady (steady.h).
#include "steady.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace steady {

namespace {

constexpr double kWayTau = 0.025;    // seconds: the velocity a jump is told by
constexpr double kPalmTau = 0.04;    // ...and the palm's, for apps
constexpr double kTwoPi = 6.283185307179586;

// How much of a new reading a low pass at `hz` takes, `dt` seconds after the last.
double Share(double hz, double dt) { return 1 / (1 + 1 / (kTwoPi * hz * dt)); }

double Length(const double v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// `q` some of the way to `to`, the short way round.
void Turn(float q[4], const float to[4], double k) {
    const float s = q[0] * to[0] + q[1] * to[1] + q[2] * to[2] + q[3] * to[3] < 0 ? -1.f : 1.f;
    float n = 0;
    for (int i = 0; i < 4; ++i) q[i] += float(k) * (s * to[i] - q[i]), n += q[i] * q[i];
    n = std::sqrt(n);
    if (!(n > 1e-6f)) return void(std::memcpy(q, to, 4 * sizeof(float)));
    for (int i = 0; i < 4; ++i) q[i] /= n;
}

}  // namespace

void Point::Start(const float x[3]) {
    for (int k = 0; k < 3; ++k) at_[k] = raw_[k] = x[k], speed_[k] = way_[k] = 0;
    doubt_ = false, since_ = 0;
}

double Point::See(const float x[3], double dt) {
    snapped_ = false;
    since_ += dt;
    double off[3], from[3];
    for (int k = 0; k < 3; ++k) off[k] = x[k] - (raw_[k] + way_[k] * since_), from[k] = x[k] - other_[k];
    if (Length(off) > kJump) {
        if (doubt_ && Length(from) < kJump) return Start(x), snapped_ = true, 1;
        for (int k = 0; k < 3; ++k) other_[k] = x[k];
        doubt_ = true;
        return 0;
    }
    doubt_ = false;
    for (int k = 0; k < 3; ++k) {
        const double v = (x[k] - raw_[k]) / since_;
        speed_[k] += Share(kSpeedCutoff, since_) * (v - speed_[k]);
        way_[k] += (1 - std::exp(-since_ / kWayTau)) * (v - way_[k]);
    }
    const double share = Share(kCutoff + kOpen * std::max(0.0, Length(speed_) - kStill), since_);
    for (int k = 0; k < 3; ++k) at_[k] += share * (x[k] - at_[k]), raw_[k] = x[k];
    since_ = 0;
    return share;
}

// A hand, seen once more, as it's held steady.
void Steady::See(Side &s, handcut::Hand &h) {
    const double dt = double(h.captureNs - s.ns) / 1e9;
    if (!s.known || dt > kLost || dt < 0) {
        for (int j = 0; j < 21; ++j) s.joint[j].Start(h.p[j]);
        s.elbow.Start(h.elbow);
        std::memcpy(s.q, h.q, sizeof s.q);
        h.Palm(s.palm);
        for (int k = 0; k < 3; ++k) s.v[k] = h.v[k];
        s.known = true, s.ns = h.captureNs;
    } else if (dt > 0) {
        bool snapped = false;
        for (int j = 0; j < 21; ++j) {
            const double share = s.joint[j].See(h.p[j], dt);
            Turn(s.q[j], h.q[j], share);
            snapped = snapped || s.joint[j].snapped();
        }
        s.elbow.See(h.elbow, dt);
        s.ns = h.captureNs;
        for (int k = 0; k < 3; ++k) {
            double palm = 0;
            for (int j : {0, 5, 9, 13, 17}) palm += s.joint[j].at()[k] / 5;
            s.v[k] = snapped ? 0 : s.v[k] + (1 - std::exp(-dt / kPalmTau)) * ((palm - s.palm[k]) / dt - s.v[k]);
            s.palm[k] = palm;
        }
    }
    for (int j = 0; j < 21; ++j)
        for (int k = 0; k < 3; ++k) h.p[j][k] = float(s.joint[j].at()[k]);
    std::memcpy(h.q, s.q, sizeof h.q);
    float gap[2] = {};
    for (int k = 0; k < 3; ++k) {
        h.elbow[k] = float(s.elbow.at()[k]), h.v[k] = float(s.v[k]);
        h.contact[k] = (h.p[4][k] + h.p[8][k]) / 2, h.pinchPoint[k] = (h.p[5][k] + h.p[9][k]) / 2;
        gap[0] += (h.p[4][k] - h.p[8][k]) * (h.p[4][k] - h.p[8][k]), gap[1] += (h.p[4][k] - h.p[12][k]) * (h.p[4][k] - h.p[12][k]);
    }
    h.pinchD[0] = std::sqrt(gap[0]), h.pinchD[1] = std::sqrt(gap[1]);
}

void Steady::Tick(const std::vector<handcut::Hand> &seen) {
    hands_.clear();
    for (int right = 0; right < 2; ++right) {
        Side &s = side_[right];
        const handcut::Hand *best = nullptr;   // the one it was, or the one that's surest
        for (const handcut::Hand &h : seen) {
            if (h.right != (right == 1)) continue;
            if (!best || (s.known && h.id == s.id) || (best->id != s.id && h.confidence > best->confidence)) best = &h;
        }
        if (!best) continue;
        s.id = best->id;
        hands_.push_back(*best);
        hands_.back().id = uint32_t(right);
        See(s, hands_.back());
    }
}

}  // namespace steady
