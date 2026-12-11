// Scenes framespace makes itself (modelscene.h).
#include "modelscene.h"

extern "C" {
#include "../sdk/Sources/CFTSpace/include/ftspace.h"
}

#include <algorithm>
#include <cstring>

namespace modelscene {

namespace {

void Bounds(world::MeshData &m) {
    for (int k = 0; k < 3; ++k) m.lo[k] = 1e30f, m.hi[k] = -1e30f;
    for (size_t v = 0; v < m.pos.size() / 3; ++v)
        for (int k = 0; k < 3; ++k) m.lo[k] = std::min(m.lo[k], m.pos[v * 3 + k]), m.hi[k] = std::max(m.hi[k], m.pos[v * 3 + k]);
    if (m.pos.empty())
        for (int k = 0; k < 3; ++k) m.lo[k] = m.hi[k] = 0;
}

// A shape added to `m` at (x, y, z) as a part of its own drawn with material slot `slot`.
void Add(world::MeshData &m, const fts_shape &s, float x, float y, float z, uint32_t slot) {
    const uint32_t base = uint32_t(m.pos.size() / 3), first = uint32_t(m.idx.size());
    for (uint32_t v = 0; v < s.vertices; ++v) {
        m.pos.push_back(s.pos[v * 3] + x), m.pos.push_back(s.pos[v * 3 + 1] + y), m.pos.push_back(s.pos[v * 3 + 2] + z);
        for (int k = 0; k < 3; ++k) m.nrm.push_back(s.nrm[v * 3 + k]);
        m.uv.push_back(s.uv[v * 2]), m.uv.push_back(s.uv[v * 2 + 1]);
    }
    for (uint32_t i = 0; i < s.indices; ++i) m.idx.push_back(base + s.idx[i]);
    m.parts.push_back({first, s.indices, slot});
}

}  // namespace

Scene FromBody(const bodyfile::Body &b) {
    Scene s;
    const int n = b.verts();
    s.mesh.pos.resize(size_t(n) * 3), s.mesh.nrm.resize(size_t(n) * 3), s.mesh.uv = b.uv;
    for (int i = 0; i < n * 3; ++i) s.mesh.pos[i] = float(b.pos[i]) * b.unit, s.mesh.nrm[i] = float(b.nrm[i]) / 127.f;
    s.mesh.uv.resize(size_t(n) * 2, 0.f);
    s.mesh.idx.assign(b.idx.begin(), b.idx.end());
    for (const bodyfile::Part &p : b.parts) s.mesh.parts.push_back({p.first * 3, p.count * 3, p.material});
    if (s.mesh.parts.empty()) s.mesh.parts.push_back({0, uint32_t(s.mesh.idx.size()), 0});
    for (const bodyfile::Material &bm : b.materials) {
        ft_material m;
        fts_material_default(&m, 0);
        std::memcpy(m.base, bm.color, sizeof m.base);
        if (bm.texture >= 0) m.base_tex = uint32_t(bm.texture) + 1;
        m.roughness = 0.75f, m.cutoff = bm.cutoff;
        if (bm.alpha == bodyfile::Material::kBlend) m.flags |= FT_MAT_BLEND;
        if (bm.alpha == bodyfile::Material::kMask) m.flags |= FT_MAT_MASK;
        if (bm.flags & bodyfile::Material::kDoubleSided) m.flags |= FT_MAT_DOUBLE_SIDED;
        if (bm.flags & bodyfile::Material::kUnlit) m.flags |= FT_MAT_UNLIT;
        s.mats.push_back(m);
    }
    for (const bodyfile::Texture &t : b.textures) {
        world::TextureData d;
        d.width = t.width, d.height = t.height, d.rgba = t.rgba, d.srgb = true;
        s.textures.push_back(std::move(d));
    }
    Bounds(s.mesh);
    return s;
}

Scene Demo() {
    Scene s;
    fts_shape shape;
    if (fts_shape_box(&shape, 0.16f, 0.16f, 0.16f) == 0) Add(s.mesh, shape, -0.22f, 0.08f, 0, 0), fts_shape_free(&shape);
    if (fts_shape_sphere(&shape, 0.09f, 40) == 0) Add(s.mesh, shape, 0, 0.09f, 0, 1), fts_shape_free(&shape);
    if (fts_shape_cone(&shape, 0.2f, 0.08f, 40) == 0) Add(s.mesh, shape, 0.22f, 0.1f, 0, 2), fts_shape_free(&shape);
    const float colours[3][3] = {{0.8f, 0.12f, 0.08f}, {0.9f, 0.9f, 0.92f}, {0.95f, 0.65f, 0.1f}};
    const float metal[3] = {0, 1, 0}, rough[3] = {0.5f, 0.2f, 0.35f};
    for (int i = 0; i < 3; ++i) {
        ft_material m;
        fts_material_default(&m, 0);
        std::memcpy(m.base, colours[i], sizeof colours[i]);
        m.metallic = metal[i], m.roughness = rough[i];
        s.mats.push_back(m);
    }
    Bounds(s.mesh);
    return s;
}

}  // namespace modelscene
