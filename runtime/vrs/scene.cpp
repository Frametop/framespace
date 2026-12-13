#include "scene.h"
#include <cmath>
#include <cstdio>
#include <cstring>
namespace vrs {
Scene::Scene(const std::vector<world::Draw> &draws, const meshgpu::Eye *eyes)
    : width(eyes[0].w), height(eyes[0].h), map(width, height) {
    // First six indices are reserved for a synthetic validation card.
    for (float y : {-1.f, 1.f})
        for (float x : {-1.f, 1.f})
            vertices.push_back({{x, y, 0}});
    indices = {0, 1, 2, 1, 3, 2};
    std::map<uint32_t, uint32_t> starts;
    int labels = 0;
    for (int e : {0, 1}) {
        const auto &eye = eyes[e];
        if (eye.w != width || eye.h != height || !eye.sees) throw std::runtime_error("Need a stereo sheet");
        const auto items = drawlist::For(draws, eye.clip, eye.at);
        for (const auto &it : items) {
            const auto &d = *it.draw;
            const auto &m = geometry.at(d.mesh);
            if (!starts.count(d.mesh)) {
                starts[d.mesh] = indices.size();
                const auto base = vertices.size();
                for (auto i : m.idx)
                    indices.push_back(base + i);
                for (size_t i = 0; i < m.pos.size() / 3; ++i) {
                    Vertex v;
                    std::memcpy(v.p, &m.pos[i * 3], 12);
                    std::memcpy(v.normal, &m.nrm[i * 3], 12);
                    std::memcpy(v.uv, &m.uv[i * 2], 8);
                    vertices.push_back(v);
                }
            }
            const auto part = d.parts[it.part];
            const auto &mat = d.mats[it.part].m;
            viewmath::Mat4 model;
            math34::ToGL(d.world, model.m);
            Item item{viewmath::Mul(eye.clip, model)};
            std::copy_n(mat.base, 4, item.color);
            item.color[3] *= d.opacity;
            parts.push_back({e, starts.at(d.mesh) + part.first, part.count, item});
            if (!(mat.flags & FT_MAT_TEXT)) continue;
            ++labels;
            int x0 = width, y0 = height, x1 = 0, y1 = 0;
            for (unsigned j = 0; j < part.count; ++j) {
                const auto &p = vertices.at(indices.at(parts.back().first + j)).p;
                const auto q = viewmath::Project(item.matrix, {p[0], p[1], p[2]});
                if (!q.finite()) throw std::runtime_error("Unprojectable label");
                const double x = std::clamp((q.x + 1) * width / 2, 0., double(width));
                const double y = std::clamp((q.y + 1) * height / 2, 0., double(height));
                x0 = std::min(x0, int(x));
                x1 = std::max(x1, int(std::ceil(x)));
                y0 = std::min(y0, int(y));
                y1 = std::max(y1, int(std::ceil(y)));
            }
            if (x1 > x0 && y1 > y0) map.Protect(e, x0 - 2, y0 - 2, x1 - x0 + 4, y1 - y0 + 4);
        }
    }
    if (parts.empty()) throw std::runtime_error("No geometry");
    std::printf("lab: %dx%d per eye, %zu stereo draw calls, %d text parts\n", width, height, parts.size(), labels);
}
} // namespace vrs
