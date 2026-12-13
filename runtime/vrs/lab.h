// Compiled only into the offscreen benchmark.
#pragma once
#include "../meshgpu.h"
#include <algorithm>
#include <cstdio>
namespace vrs {
inline std::map<uint32_t, world::MeshData> geometry;
inline bool fullClear = false;
struct ClearTrial {
    std::vector<double> times[2];
    static bool Full(uint64_t id) { return (id ^ (id >> 1)) & 1; }
    void Record(uint64_t id, double ms) { times[Full(id)].push_back(ms); }
    void Report() {
        for (int i : {0, 1}) {
            auto &t = times[i];
            if (t.empty()) continue;
            std::sort(t.begin(), t.end());
            std::printf("lab: GLES %s clear GPU p50/95 %.3f/%.3f ms (%zu)\n", i ? "full" : "scissored",
                        t[(50 * t.size() - 1) / 100], t[(95 * t.size() - 1) / 100], t.size());
        }
    }
};
bool Run(const std::vector<world::Draw> &draws, const meshgpu::Eye *eyes);
} // namespace vrs
