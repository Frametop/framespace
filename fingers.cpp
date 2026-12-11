// The hands as ft-space touches with them (fingers.h).
#include "fingers.h"

#include "../pointer/driver/hands/typinggate.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cmath>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iterator>
#include <string>

namespace fingers {

namespace {

constexpr int kTips[5] = {4, 8, 12, 16, 20};   // thumb, index, middle, ring, little
constexpr int kPalm = 0;                       // its touch, among a hand's: the fingertips go by their landmark
constexpr float kPalmOut = 0.012f;             // how far in front of the hand's bones its palm's skin is
constexpr float kJump = 0.15f;                 // metres no hand moves between two sightings: it's another, or was seen wrong

bool Unit(float v[3]) {
    const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(len > 1e-6f)) return v[0] = v[1] = v[2] = 0, false;
    for (int k = 0; k < 3; ++k) v[k] /= len;
    return true;
}

// The palm's middle, at its skin, and the way it faces.
void Palm(const Hand &h, float at[3], float faces[3]) {
    float a[3], b[3];
    for (int k = 0; k < 3; ++k) {
        a[k] = h.p[5][k] - h.p[0][k], b[k] = h.p[17][k] - h.p[0][k];
        at[k] = (h.p[0][k] + h.p[5][k] + h.p[9][k] + h.p[13][k] + h.p[17][k]) / 5;
    }
    // from the wrist, the index's knuckle crossed with the little finger's: out of a left palm's back
    const float s = h.right ? -1.f : 1.f;
    faces[0] = s * (b[1] * a[2] - b[2] * a[1]), faces[1] = s * (b[2] * a[0] - b[0] * a[2]), faces[2] = s * (b[0] * a[1] - b[1] * a[0]);
    Unit(faces);
    for (int k = 0; k < 3; ++k) at[k] += faces[k] * kPalmOut;
}

}  // namespace

void Fingers::Tick(const std::vector<Hand> &hands, uint64_t sighting, const bool held[2]) {
    const bool fresh = sighting != sighting_;
    sighting_ = sighting;
    touches_.clear();
    std::map<uint32_t, Tip> now;
    for (const Hand &h : hands) {
        if (held[h.right ? 1 : 0]) continue;
        auto add = [&](int which, const float at[3], const float points[3], bool palm) {
            touch::Touch t;
            t.hand = HandId(h.id), t.id = t.hand * 32 + uint32_t(which), t.palm = palm, t.moved = true;
            std::memcpy(t.tip, at, sizeof t.tip), std::memcpy(t.points, points, sizeof t.points);
            std::memcpy(t.from, at, sizeof t.from);   // just seen: what it's in already isn't pressed
            const auto was = was_.find(t.id);
            if (fresh && was != was_.end()) {
                const float *o = was->second.at;
                if (std::fabs(at[0] - o[0]) < kJump && std::fabs(at[1] - o[1]) < kJump && std::fabs(at[2] - o[2]) < kJump)
                    std::memcpy(t.from, o, sizeof t.from);
            }
            std::memcpy(now[t.id].at, at, sizeof t.tip);
            touches_.push_back(t);
        };
        for (int tip : kTips) {
            float points[3];
            for (int k = 0; k < 3; ++k) points[k] = h.p[tip][k] - h.p[tip - 1][k];
            Unit(points);
            add(tip, h.p[tip], points, false);
        }
        float at[3], faces[3];
        Palm(h, at, faces);
        add(kPalm, at, faces, true);
    }
    was_ = std::move(now);
}

const bool *Typing::Held(int64_t nowNs) {
    if (readNs_ && nowNs - readNs_ < 100'000'000) return held_;
    readNs_ = nowNs;
    const std::string path = "/run/user/" + std::to_string(getuid()) + "/frametop-hands/typing";
    std::ifstream in(path);
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    struct stat st;
    timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    const double age = stat(path.c_str(), &st) == 0 ? double(t.tv_sec - st.st_mtim.tv_sec) + double(t.tv_nsec - st.st_mtim.tv_nsec) / 1e9 : -1;
    fthand::TypingGate gate;
    gate.Set(text, age);
    held_[0] = gate.held[0], held_[1] = gate.held[1];
    return held_;
}

}  // namespace fingers
