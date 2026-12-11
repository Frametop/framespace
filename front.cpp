// What of the shared space goes over the wearer's hands (front.h).
#include "front.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace front {

namespace {

constexpr int kSides = 8;
constexpr float kFlesh = 0.012f;   // half as thick as a palm
constexpr float kLoose = 0.02f;    // a thing's box, this much bigger: a hand has thickness too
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

// Whether the way from `eye` to kNearer short of `joint` goes through the box `lo` to `hi`, all in
// its own space; `nearer` is kNearer there.
bool Through(V eye, V joint, const float lo[3], const float hi[3], float nearer) {
    const V way = joint - eye;
    const float len = std::sqrt(Dot(way, way));
    float from = 0, to = len > 1e-6f ? 1 - nearer / len : 0;
    const float at[3] = {eye.x, eye.y, eye.z}, d[3] = {way.x, way.y, way.z};
    for (int k = 0; k < 3; ++k) {
        if (std::fabs(d[k]) < 1e-9f) {
            if (at[k] < lo[k] || at[k] > hi[k]) return false;
            continue;
        }
        const float a = (lo[k] - at[k]) / d[k], b = (hi[k] - at[k]) / d[k];
        from = std::max(from, std::min(a, b)), to = std::min(to, std::max(a, b));
    }
    return from <= to;
}

}  // namespace

void Shape(const handcut::Hand &hand, std::vector<float> &out) {
    handcut::MatteParams snug;
    snug.marginDeg = 0, snug.motionMs = 0, snug.minMarginM = kWider;
    handcut::Matte matte;
    const double head[3] = {0, 0, 0};
    handcut::BuildMatte({hand}, {}, head, snug, matte);
    for (const handcut::Capsule &c : matte.caps) Rod(Of(c.a), Of(c.b), c.ra, c.rb, out);
    for (const auto &b : kPalm) Rod(Of(hand.p[b[0]]), Of(hand.p[b[1]]), kFlesh + kWider, kFlesh + kWider, out);
}

std::vector<world::Draw> Before(const std::vector<handcut::Hand> &hands, const std::vector<world::Draw> &draws, const float eyes[2][3]) {
    std::vector<world::Draw> before;
    if (hands.empty()) return before;
    for (const world::Draw &d : draws) {
        math34::M inv;
        if (!math34::Inverse(d.world, inv)) continue;
        const float *m = inv.m, scale = std::max({std::sqrt(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]), std::sqrt(m[1] * m[1] + m[5] * m[5] + m[9] * m[9]),
                                                  std::sqrt(m[2] * m[2] + m[6] * m[6] + m[10] * m[10])});
        float lo[3], hi[3], eye[2][3];
        for (int k = 0; k < 3; ++k) lo[k] = d.lo[k] - kLoose * scale, hi[k] = d.hi[k] + kLoose * scale;
        for (int e = 0; e < 2; ++e) math34::Apply(inv, eyes[e], eye[e]);
        const bool any = std::any_of(hands.begin(), hands.end(), [&](const handcut::Hand &h) {
            for (int j = 0; j < 21; ++j) {
                float joint[3];
                math34::Apply(inv, h.p[j], joint);
                for (int e = 0; e < 2; ++e)
                    if (Through(Of(eye[e]), Of(joint), lo, hi, kNearer * scale)) return true;
            }
            return false;
        });
        if (any) before.push_back(d);
    }
    return before;
}

void Hands::Tick(const std::vector<handcut::Hand> &hands) {
    bool same = hands.size() == hands_.size();
    for (size_t i = 0; same && i < hands.size(); ++i)
        for (int j = 0; same && j < 21; ++j) {
            const V moved = Of(hands[i].p[j]) - Of(hands_[i].p[j]);
            same = Dot(moved, moved) < kMoved * kMoved;
        }
    if (same) return;
    ++version_;
    hands_ = hands;
    triangles_.clear();
    for (const handcut::Hand &h : hands_) Shape(h, triangles_);
}

}  // namespace front
