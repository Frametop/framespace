// The outermost points of a mesh: enough of them that their convex hull is nearly its own, and
// few enough to look at many times a second (backing.h). Header only, no GPU.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace corners {

constexpr int kWays = 120;   // looked for, spread evenly; a box's eight corners besides

// Of `pos` (x, y, z a vertex), the farthest each of many ways, once each. The ways are spread for
// a mesh as deep as it's wide and tall: a thin disc's are found all round its rim.
inline std::vector<float> Of(const std::vector<float> &pos) {
    const size_t n = pos.size() / 3;
    std::vector<float> out;
    if (!n) return out;
    float lo[3], hi[3], k[3];
    for (int a = 0; a < 3; ++a) lo[a] = hi[a] = pos[size_t(a)];
    for (size_t i = 0; i < n; ++i)
        for (size_t a = 0; a < 3; ++a) lo[a] = std::min(lo[a], pos[i * 3 + a]), hi[a] = std::max(hi[a], pos[i * 3 + a]);
    for (int a = 0; a < 3; ++a) k[a] = hi[a] - lo[a] > 1e-6f ? 2 / (hi[a] - lo[a]) : 0;
    std::vector<size_t> found;
    auto look = [&](float x, float y, float z) {
        size_t best = 0;
        float most = -1e30f;
        for (size_t i = 0; i < n; ++i) {
            const float d = pos[i * 3] * x * k[0] + pos[i * 3 + 1] * y * k[1] + pos[i * 3 + 2] * z * k[2];
            if (d > most) most = d, best = i;
        }
        found.push_back(best);
    };
    for (int c = 0; c < 8; ++c) look((c & 1) ? 1.f : -1.f, (c & 2) ? 1.f : -1.f, (c & 4) ? 1.f : -1.f);
    for (int i = 0; i < kWays; ++i) {   // a spiral down a ball
        const float y = 1 - 2 * (float(i) + 0.5f) / kWays, r = std::sqrt(1 - y * y), t = 2.399963f * float(i);
        look(r * std::cos(t), y, r * std::sin(t));
    }
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());
    for (size_t i : found) out.insert(out.end(), &pos[i * 3], &pos[i * 3] + 3);
    return out;
}

}  // namespace corners
