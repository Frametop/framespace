// The viewer, told to the apps (tracking.h).
#include "tracking.h"

#include "../hands/frametop/fh_headpose.h"

#include <algorithm>
#include <cstring>

namespace tracking {

namespace {

constexpr int64_t kHeadNs = 11'000'000;   // the head is told this often, with no new sighting of the hands

// a * b, quaternions x y z w.
void Times(const double a[4], const float b[4], float out[4]) {
    out[0] = float(a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1]);
    out[1] = float(a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0]);
    out[2] = float(a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3]);
    out[3] = float(a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]);
}

// A hand in the room, in the space `to` takes the room to.
void Put(const handcut::Hand &h, const world::M &to, ft_hand &out) {
    handcut::Mat turned{};
    std::memcpy(turned.m, to.m, sizeof turned.m);
    double turn[4];
    fhhead::MatToQuat(turned, turn);
    out.tracked = 1;
    math34::ApplyDir(to, h.v, out.velocity);
    math34::Apply(to, h.elbow, out.elbow);
    for (int j = 0; j < FT_HAND_JOINTS; ++j) {
        out.radius[j] = h.radius[j];
        math34::Apply(to, h.p[j], out.joint[j].p);
        Times(turn, h.q[j], out.joint[j].q);
    }
}

}  // namespace

// The hands there are, and those just lost, still.
std::vector<handcut::Hand> Tracking::Held(const std::vector<handcut::Hand> &hands, int64_t nowNs) {
    std::vector<handcut::Hand> held = hands;
    for (int side = 0; side < 2; ++side) {
        Last &last = last_[side];
        const auto here = std::find_if(hands.begin(), hands.end(), [&](const handcut::Hand &h) { return h.right == (side == 1); });
        if (here != hands.end()) {
            last.hand = *here, last.seenNs = nowNs;
        } else if (nowNs - last.seenNs <= kHoldNs) {
            for (float &v : last.hand.v) v = 0;
            held.push_back(last.hand);
        }
    }
    return held;
}

void Tracking::Tick(world::World &world, const handcut::Mat *head, const std::vector<handcut::Hand> &hands, uint64_t sightings, int64_t nowNs,
                    bool drawn) {
    const std::vector<world::World::Watcher> watchers = world.Watchers();
    // seen again, or lost since, or lost for good; or drawn hands, moved on
    const std::vector<handcut::Hand> held = Held(hands, nowNs);
    const bool due = nowNs - toldNs_ >= kHeadNs;
    const bool seen = sightings != sightings_ || hands.size() != hands_ || held.size() != held_ || (drawn && due && !hands.empty());
    if (watchers.empty() || (!seen && !due)) return;
    sightings_ = sightings, hands_ = hands.size(), held_ = held.size(), toldNs_ = nowNs;
    for (const world::World::Watcher &w : watchers) {
        world::M to;
        if (!math34::Inverse(w.pose, to)) continue;
        ft_ev_tracked ev{};
        ev.scene = w.scene;
        if ((w.flags & FT_TRACK_HEAD) && head) {
            world::M at;
            std::memcpy(at.m, head->m, sizeof at.m);
            at = math34::Mul(to, at);
            std::memcpy(ev.head, at.m, sizeof ev.head);
            ev.flags |= FT_TRACK_HEAD, ev.head_ns = uint64_t(nowNs);
        }
        if ((w.flags & FT_TRACK_HANDS) && seen) {
            ev.flags |= FT_TRACK_HANDS, ev.hands_late_ns = uint64_t(lateNs_);
            for (const handcut::Hand &h : held) {
                if (!h.fit) continue;   // no skeleton: nothing says which way its joints turn
                Put(h, to, ev.hand[h.right ? 1 : 0]);
                ev.hands_ns = std::max(ev.hands_ns, uint64_t(drawn ? nowNs : h.captureNs));
            }
            if (!ev.hands_ns) ev.hands_ns = uint64_t(nowNs);   // (none)
        }
        if (ev.flags) world.Tracked(w.app, ev);
    }
}

}  // namespace tracking
