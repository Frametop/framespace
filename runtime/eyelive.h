// The only eye data source. No action set, camera access or input changes.
#pragma once

#include "eyepoll.h"
#include <openvr.h>

namespace gaze {

Eligibility Presence();

class Live {
public:
    explicit Live(bool steer) : control(steer), poll_(steer) {}
    void Event(const vr::VREvent_t &ev);
    void Tick(const char *pause, const vr::TrackedDevicePose_t &hmd, uint64_t frame, const world::World &world, bool sampleNow);
    void Suspend() { poll_.Interrupt(control,"exclusive VR"); }
    Control control;

private:
    Poll poll_;
    uint64_t version_ = ~0ULL;
    std::vector<std::pair<uint64_t,uint32_t>> scenes_;
};

} // namespace gaze
