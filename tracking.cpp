// The viewer, told to the apps (tracking.h).
#include "tracking.h"

#include "../hands/include/fh_headpose.h"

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

void Tracking::Tick(world::World &world, const handcut::Mat *head, const std::vector<handcut::Hand> &hands, uint64_t sightings, int64_t nowNs) {
    const std::vector<world::World::Watcher> watchers = world.Watchers();
    // seen again, or lost since
    const bool seen = sightings != sightings_ || hands.size() != hands_;
    if (watchers.empty() || (!seen && nowNs - toldNs_ < kHeadNs)) return;
    sightings_ = sightings, hands_ = hands.size(), toldNs_ = nowNs;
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
            ev.flags |= FT_TRACK_HANDS, ev.hands_ns = uint64_t(nowNs);
            for (const handcut::Hand &h : hands) {
                if (!h.fit) continue;   // no skeleton: nothing says which way its joints turn
                Put(h, to, ev.hand[h.right ? 1 : 0]);
                ev.hands_ns = uint64_t(h.captureNs);
            }
        }
        if (ev.flags) world.Tracked(w.app, ev);
    }
}

}  // namespace tracking
