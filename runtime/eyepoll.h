// Keep eligibility, sample cadence and provider access testable without VR.
#pragma once
#include "eyeconsent.h"
#include "gaze.h"

namespace gaze {

struct Eligibility {
    bool sceneClear = false, worn = false, allowed = false;
};

class Poll {
public:
    explicit Poll(bool steer) : steer_(steer) {}

    template<class State, class Read, class Clock>
    void Tick(Control &control, bool enabled, uint64_t frame, Vec head, eyeconsent::Grant grant,
              State state, Read read, Clock clock) {
        const double now = clock();
        control.Expire(now);
        if (!enabled || !frame || !head.finite() || head.norm() < .99) return control.Reset("inactive");
        if (!eyeconsent::Allows(grant,steer_)) {
            wornSince_ = -1;
            return control.Reset("no consent");
        }
        if (frame == frame_) return;
        if (frame < frame_) control.Reset("clock reset");
        frame_ = frame;
        const auto gate = state();
        if (!gate.worn || !gate.sceneClear || !gate.allowed) {
            wornSince_ = -1;
            return control.Reset(!gate.sceneClear ? "paused" : !gate.worn ? "away" : "SteamVR permission unavailable");
        }
        // Brief pulses of the proximity sensor must not start sampling.
        if (wornSince_ < 0 || now-checkedAt_ > .1) wornSince_ = now;
        checkedAt_ = now;
        if (now-wornSince_ < 1.) return control.Reset("checking wear");
        const auto pair = read();
        const double received = clock();
        if (received-now > .033) return control.Reset("slow source");
        control.Sample(received,head,pair);
    }

private:
    const bool steer_;
    uint64_t frame_ = 0;
    double wornSince_ = -1, checkedAt_ = -1;
};
} // namespace gaze
