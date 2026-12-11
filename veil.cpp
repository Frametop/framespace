// The hands as shapes that hide what's behind them (veil.h).
#include "veil.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace veil {

namespace {

constexpr int kSides = 8;
constexpr double kSnug = 0.002;     // how much wider than a finger its shape is
constexpr float kFlesh = 0.012f;   // half as thick as a palm
// what the fingers' capsules leave out: the palm, and the thumb's web
constexpr int kPalm[][2] = {{0, 1}, {0, 5}, {0, 9}, {0, 13}, {0, 17}, {1, 5}, {2, 5}, {5, 9}, {9, 13}, {13, 17}};

struct V {
    float x, y, z;
};
V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V Cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V Unit(V a) {
    const float n = std::sqrt(Dot(a, a));
    return n > 1e-9f ? a * (1 / n) : V{0, 0, 0};
}
V Of(const float p[3]) { return {p[0], p[1], p[2]}; }

// A tapered rod with round ends.
void Rod(V a, V b, float ra, float rb, std::vector<float> &out) {
    V along = Unit(b - a);
    if (Dot(along, along) < 0.5f) along = {0, 1, 0};
    const V x = Unit(Cross(along, std::fabs(along.y) < 0.9f ? V{0, 1, 0} : V{1, 0, 0})), y = Cross(along, x);
    const float r = 0.7071f;
    const struct { V at; float wide; } rings[6] = {{a - along * ra, 0}, {a - along * (ra * r), ra * r}, {a, ra}, {b, rb}, {b + along * (rb * r), rb * r}, {b + along * rb, 0}};
    auto point = [&](int ring, int side) {
        const float t = float(2 * M_PI) * float(side) / kSides;
        return rings[ring].at + x * (rings[ring].wide * std::cos(t)) + y * (rings[ring].wide * std::sin(t));
    };
    auto add = [&](V p) { out.insert(out.end(), {p.x, p.y, p.z}); };
    for (int k = 0; k + 1 < 6; ++k)
        for (int s = 0; s < kSides; ++s) {
            const V p = point(k, s), q = point(k, s + 1), u = point(k + 1, s), w = point(k + 1, s + 1);
            if (k > 0) add(p), add(q), add(u);      // (at the round ends' tips a ring is a point)
            if (k < 4) add(q), add(w), add(u);
        }
}

// Whether one of a hand's joints is within `reach` of a scene's box.
bool At(const float p[21][3], const world::Placed &s, float reach) {
    if (s.kind == FT_IMMERSIVE) return true;   // all round them
    math34::M inv;
    if (!math34::Inverse(s.pose, inv)) return false;
    const float scale = std::max(std::sqrt(s.pose.m[0] * s.pose.m[0] + s.pose.m[4] * s.pose.m[4] + s.pose.m[8] * s.pose.m[8]), 1e-4f);
    for (int j = 0; j < 21; ++j) {
        float q[3];
        math34::Apply(inv, p[j], q);
        bool in = true;
        for (int k = 0; k < 3; ++k) in = in && q[k] >= s.lo[k] - (k == 2 ? std::max(reach, kBehind) : reach) / scale && q[k] <= s.hi[k] + reach / scale;
        if (in) return true;
    }
    return false;
}

}  // namespace

void Shape(const handcut::Hand &hand, std::vector<float> &out) {
    handcut::MatteParams snug;
    snug.marginDeg = 0, snug.motionMs = 0, snug.minMarginM = kSnug;
    handcut::Matte matte;
    const double head[3] = {0, 0, 0};
    handcut::BuildMatte({hand}, {}, head, snug, matte);
    for (const handcut::Capsule &c : matte.caps) Rod(Of(c.a), Of(c.b), c.ra, c.rb, out);
    for (const auto &b : kPalm) Rod(Of(hand.p[b[0]]), Of(hand.p[b[1]]), kFlesh, kFlesh, out);
}

void Veil::Tick(const std::vector<handcut::Hand> &hands, const std::vector<world::Placed> &scenes) {
    std::vector<const handcut::Hand *> at;
    for (const handcut::Hand &h : hands) {
        const bool was = std::any_of(drawn_.begin(), drawn_.end(), [&](const Drawn &d) { return d.id == h.id; });
        if (std::any_of(scenes.begin(), scenes.end(), [&](const world::Placed &s) { return At(h.p, s, was ? kAway : kAt); })) at.push_back(&h);
    }
    bool same = at.size() == drawn_.size();
    for (size_t i = 0; same && i < at.size(); ++i) {
        same = at[i]->id == drawn_[i].id;
        for (int j = 0; same && j < 21; ++j) same = std::sqrt(Dot(Of(at[i]->p[j]) - Of(drawn_[i].p[j]), Of(at[i]->p[j]) - Of(drawn_[i].p[j]))) < kMoved;
    }
    if (same) return;
    ++version_;
    drawn_.clear(), triangles_.clear();
    for (const handcut::Hand *h : at) {
        Drawn d;
        d.id = h->id;
        std::memcpy(d.p, h->p, sizeof d.p);
        drawn_.push_back(d);
        Shape(*h, triangles_);
    }
}

}  // namespace veil
