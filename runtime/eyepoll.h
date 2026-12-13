// Presence is independent of drawing. A handoff can interrupt sampling
// without either assuming continuous wear or losing verified wear time.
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

    void Interrupt(Control &control, const char *why) {
        wornSince_ = -1;
        eligible_ = false;
        control.Reset(why);
    }

    // A scene-state notification has no payload. Recheck now, even if
    // Tick already ran this refresh. Never infer wear from an event.
    template<class State>
    void Event(Control &control, Stats::Event event, State state) {
        ++control.stats.events[event];
        if (event == Stats::Doff) return Interrupt(control,"away");
        if (event == Stats::Dashboard) return Interrupt(control,"paused");
        if (!Check(control,state())) return;
        if (event == Stats::Scene) ++control.stats.clearScene;
        else control.GeometryChanged();
    }

    template<class State, class Read, class Clock>
    void Tick(Control &control, bool enabled, uint64_t frame, Vec head, eyeconsent::Grant grant,
              State state, Read read, Clock clock, const char *pause = "inactive") {
        const double now = clock();
        if (!frame || !head.finite() || head.norm() < .99) return Interrupt(control,"inactive");
        if (!eyeconsent::Allows(grant,steer_)) return Interrupt(control,"no consent");
        if (frame < frame_ || now < checkedAt_) Interrupt(control,"clock reset");
        if (wornSince_ >= 0 && now-checkedAt_ > .1) Interrupt(control,"presence gap");
        if (frame == frame_) {
            control.Expire(now);
            if (!enabled) control.Reset(pause);
            return;
        }
        frame_ = frame;
        if (!Check(control,state())) return;
        if (wornSince_ < 0) wornSince_ = now;
        const double dt = now-checkedAt_;
        checkedAt_ = now;
        const bool prior = eligible_;
        eligible_ = enabled && now-wornSince_ >= 1.;
        if (!enabled) return control.Reset(pause);
        if (!eligible_) return control.Reset("checking wear");
        control.Expire(now);
        if (prior) {
            control.stats.eligible += dt;
            if (control.tracking()) control.stats.tracked += dt;
        }
        const auto pair = read();
        const double received = clock();
        if (received-now > .033) {
            ++control.stats.reads;
            ++control.stats.slow;
            return control.Reset("slow source");
        }
        control.Sample(received,head,pair);
    }

private:
    bool Check(Control &control, Eligibility gate) {
        if (gate.worn && gate.sceneClear && gate.allowed) return true;
        Interrupt(control,!gate.sceneClear ? "paused" : !gate.worn ? "away" : "SteamVR permission unavailable");
        return false;
    }
    const bool steer_;
    bool eligible_ = false;
    uint64_t frame_ = 0;
    double wornSince_ = -1, checkedAt_ = -1;
};
} // namespace gaze
