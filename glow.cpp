// What's pointed at and pressed, shown (glow.h).
#include "glow.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace glow {

namespace {

// How fast each comes and goes: seconds to get two thirds of the way.
constexpr double kHoverIn = 0.06, kHoverOut = 0.12, kPressIn = 0.03, kPressOut = 0.10;
constexpr float kGone = 0.01f;       // this little of it is none
constexpr double kRaiseTime = 0.02;  // it rises to a fingertip and sinks under it faster: it's moved by hand
constexpr float kStill = 0.001f;     // metres the light's middle moves without drawing again
constexpr float kLift = 0.0025f;     // metres its edges move out when pointed at, and in when pressed
constexpr float kLeast = 0.96f, kMost = 1.05f;             // but no smaller or bigger than this
constexpr float kReach = 0.7f, kReachLeast = 0.03f, kReachMost = 0.25f;   // how far the light reaches: of its size, and metres

// `v` on its way to `to`. True if it moved enough to see.
bool Ease(float &v, float to, double in, double out, double dt) {
    if (v == to) return false;
    const float was = v;
    v += (to - v) * float(1 - std::exp(-dt / (to > v ? in : out)));
    if (std::fabs(to - v) < kGone) v = to;
    return v != was;
}

// A thing's box in the room.
struct Box {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    void Add(const world::Draw &d) {
        for (int c = 0; c < 8; ++c) {
            const float p[3] = {c & 1 ? d.hi[0] : d.lo[0], c & 2 ? d.hi[1] : d.lo[1], c & 4 ? d.hi[2] : d.lo[2]};
            float q[3];
            math34::Apply(d.world, p, q);
            for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], q[k]), hi[k] = std::max(hi[k], q[k]);
        }
    }
};

Thing Of(const world::Draw &d) {
    Thing t;
    t.app = d.app, t.scene = d.scene, t.lights = d.lights, t.part = d.part;
    return t;
}

}  // namespace

void Glow::Tick(const std::vector<On> &on, double dt) {
    std::map<Thing, On> now;
    for (const On &o : on) {
        if (!o.thing) continue;
        const auto had = now.find(o.thing);
        if (had == now.end()) now[o.thing] = o;
        else if (o.pressed && !had->second.pressed) had->second = o;   // the one pressing says where
        else if (o.pressed == had->second.pressed && o.raise > had->second.raise) had->second = o;
    }
    for (const auto &n : now) {
        const bool fresh = !levels_.count(n.first);
        Level &l = levels_[n.first];
        float moved = 0;
        for (int k = 0; k < 3; ++k) moved = std::max(moved, std::fabs(l.at[k] - n.second.at[k]));
        if (fresh || moved > kStill) std::memcpy(l.at, n.second.at, sizeof l.at), ++version_;
    }
    for (auto it = levels_.begin(); it != levels_.end();) {
        const auto n = now.find(it->first);
        Level &l = it->second;
        const bool lit = n != now.end(), pressed = lit && n->second.pressed;
        if (Ease(l.hover, lit ? 1 : 0, kHoverIn, kHoverOut, dt)) ++version_;
        if (Ease(l.press, pressed ? 1 : 0, kPressIn, kPressOut, dt)) ++version_;
        const float raise = lit ? n->second.raise : 0, by = raise - l.raise;
        if (lit && raise > 0) std::memcpy(l.out, n->second.out, sizeof l.out);
        if (by != 0) {
            l.raise = std::fabs(by) < 0.0003f ? raise : l.raise + by * float(1 - std::exp(-dt / kRaiseTime));
            ++version_;
        }
        if (!lit && l.raise == 0 && l.hover == 0 && l.press == 0) it = levels_.erase(it);
        else ++it;
    }
}

void Glow::Light(std::vector<world::Draw> &draws) const {
    if (levels_.empty()) return;
    std::map<Thing, Box> boxes;
    for (const world::Draw &d : draws) {
        const Thing t = Of(d);
        if (t && levels_.count(t)) boxes[t].Add(d);
    }
    for (world::Draw &d : draws) {
        const Thing t = Of(d);
        const auto box = boxes.find(t);
        if (box == boxes.end()) continue;
        const Level &l = levels_.at(t);
        const Box &b = box->second;
        float size = 0;
        for (int k = 0; k < 3; ++k) size = std::max(size, (b.hi[k] - b.lo[k]) / 2);
        if (!(size > 1e-4f) || !std::isfinite(size)) continue;
        d.hover = l.hover, d.press = l.press;
        std::memcpy(d.spot, l.at, sizeof d.spot);
        d.reach = std::min(std::max(size * kReach, kReachLeast), kReachMost);
        // grown about its middle, all its parts as one. (Towards the viewer only to a fingertip: a
        // window's layers are a millimetre apart, and it covers those in front of it.)
        const float s = std::min(std::max(1 + kLift * (l.hover - 2 * l.press) / size, kLeast), kMost);
        math34::M grow;
        for (int k = 0; k < 3; ++k) grow.m[k * 5] = s, grow.m[k * 4 + 3] = (b.lo[k] + b.hi[k]) / 2 * (1 - s) + l.out[k] * l.raise;
        d.world = math34::Mul(grow, d.world);
    }
}

}  // namespace glow
