// libftspace's models from files (include/ftspace_asset.h): picking the reader, checking what it
// read against the protocol's limits, and sending it.
#include "include/ftspace_asset.h"

#include "asset.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

struct fts_asset {
    ftasset::Asset a;
};

namespace ftasset {

namespace {

std::string Lower(std::string s) {
    for (char &c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string Extension(const std::string &path) {
    const size_t slash = path.find_last_of('/'), dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "";
    return Lower(path.substr(dot));
}

// Within the protocol's limits (ftspace_proto.h), so a send can't be refused half way.
bool Fits(const Asset &a, std::string &err) {
    size_t bytes = 0;
    for (const Image &im : a.images) bytes += im.rgba.size();
    for (const Mesh &m : a.meshes) {
        if (m.pos.empty() || m.idx.empty()) return err = "a mesh with no triangles", false;
        if (m.pos.size() / 3 > FT_MAX_MESH_VERTICES) return err = "a mesh of more than " + std::to_string(FT_MAX_MESH_VERTICES) + " vertices", false;
        if (m.parts.empty() || m.parts.size() > FT_MAX_MESH_PARTS) return err = "a mesh of more than " + std::to_string(FT_MAX_MESH_PARTS) + " materials", false;
        bytes += m.pos.size() * 4 * 8 / 3 + m.idx.size() * 4;
    }
    for (const Node &n : a.nodes)
        if (n.mats.size() > FT_MAX_MODEL_MATERIALS) return err = "a node of more than " + std::to_string(FT_MAX_MODEL_MATERIALS) + " materials", false;
    if (a.meshes.size() > FT_MAX_MESHES / 2) return err = "more than " + std::to_string(FT_MAX_MESHES / 2) + " meshes", false;
    if (a.images.size() > FT_MAX_TEXTURES / 2) return err = "more than " + std::to_string(FT_MAX_TEXTURES / 2) + " textures", false;
    if (a.mats.size() > FT_MAX_MATERIALS / 2) return err = "more than " + std::to_string(FT_MAX_MATERIALS / 2) + " materials", false;
    if (a.nodes.size() + 1 > FT_MAX_ENTITIES / 2) return err = "more than " + std::to_string(FT_MAX_ENTITIES / 2 - 1) + " nodes", false;
    if (bytes > FT_MAX_BYTES / 2) return err = "more than " + std::to_string(FT_MAX_BYTES / 2 >> 20) + " MB of meshes and textures", false;
    for (size_t i = 0; i < a.nodes.size(); ++i)
        if (a.nodes[i].parent >= int(i)) return err = "a node before its parent", false;
    return true;
}

// Only the nodes with something to draw at or below them: USD's materials, shaders and scopes,
// and a glTF file's cameras and lights, aren't entities.
void Prune(Asset &a) {
    std::vector<char> keep(a.nodes.size());
    for (size_t i = a.nodes.size(); i-- > 0;) {
        if (a.nodes[i].mesh >= 0 || a.nodes[i].input || a.nodes[i].collides) keep[i] = 1;
        if (keep[i] && a.nodes[i].parent >= 0 && size_t(a.nodes[i].parent) < i) keep[size_t(a.nodes[i].parent)] = 1;
    }
    std::vector<int> moved(a.nodes.size(), -1);
    std::vector<Node> kept;
    for (size_t i = 0; i < a.nodes.size(); ++i) {
        if (!keep[i]) continue;
        Node n = std::move(a.nodes[i]);
        n.parent = n.parent >= 0 ? moved[size_t(n.parent)] : -1;
        moved[i] = int(kept.size());
        kept.push_back(std::move(n));
    }
    a.nodes = std::move(kept);
}

std::vector<std::array<float, 12>> World(const Asset &a) {
    std::vector<std::array<float, 12>> w(a.nodes.size());
    for (size_t i = 0; i < a.nodes.size(); ++i) {
        const Node &n = a.nodes[i];
        Mul(n.parent < 0 ? a.root : w[n.parent].data(), n.m, w[i].data());
    }
    return w;
}

}  // namespace

void Mul(const float a[12], const float b[12], float out[12]) {
    float r[12];
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 4; ++col) {
            float v = col == 3 ? a[row * 4 + 3] : 0;
            for (int k = 0; k < 3; ++k) v += a[row * 4 + k] * b[k * 4 + col];
            r[row * 4 + col] = v;
        }
    }
    std::memcpy(out, r, sizeof r);
}

ft_material DefaultMaterial(float r, float g, float b) {
    ft_material m{};
    m.base[0] = r, m.base[1] = g, m.base[2] = b, m.base[3] = 1;
    m.roughness = 0.5f, m.cutoff = 0.5f, m.normal_scale = 1;
    return m;
}

void ComputeNormals(Mesh &m) {
    const size_t n = m.pos.size() / 3;
    m.nrm.assign(n * 3, 0.0f);
    for (size_t t = 0; t + 2 < m.idx.size(); t += 3) {
        const float *p0 = &m.pos[m.idx[t] * 3], *p1 = &m.pos[m.idx[t + 1] * 3], *p2 = &m.pos[m.idx[t + 2] * 3];
        const float e1[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]}, e2[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
        const float f[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        for (int k = 0; k < 3; ++k)
            for (int c = 0; c < 3; ++c) m.nrm[m.idx[t + k] * 3 + c] += f[c];   // weighted by area
    }
    for (size_t v = 0; v < n; ++v) {
        float *p = &m.nrm[v * 3];
        const float len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        if (len > 1e-12f) p[0] /= len, p[1] /= len, p[2] /= len;
        else p[0] = 0, p[1] = 1, p[2] = 0;
    }
}

}  // namespace ftasset

extern "C" {

fts_asset *fts_asset_load(const char *path, char *err, size_t err_size) {
    std::string why;
    fts_asset *out = new (std::nothrow) fts_asset;
    if (!out) {
        std::snprintf(err, err_size, "out of memory");
        return nullptr;
    }
    const std::string p = path ? path : "", ext = ftasset::Extension(p);
    bool ok = false;
    try {
        if (ext == ".usd" || ext == ".usda" || ext == ".usdc" || ext == ".usdz") ok = ftasset::LoadUsd(p, out->a, why);
        else if (ext == ".gltf" || ext == ".glb") ok = ftasset::LoadGltf(p, out->a, why);
        else why = "not a model file (.usd, .usda, .usdc, .usdz, .gltf or .glb)";
        if (ok && out->a.meshes.empty()) ok = false, why = "nothing in it to draw";
        if (ok) ftasset::ShrinkTo(out->a.images, ftasset::kMaxTextures);
        if (ok) ok = ftasset::Fits(out->a, why);   // parents first, which Prune relies on
        if (ok) ftasset::Prune(out->a);
    } catch (const std::bad_alloc &) {
        ok = false, why = "out of memory";
    }
    if (!ok) {
        std::snprintf(err, err_size, "%s: %s", p.c_str(), why.c_str());
        delete out;
        return nullptr;
    }
    return out;
}

void fts_asset_free(fts_asset *a) { delete a; }

void fts_asset_info(const fts_asset *a, struct fts_asset_info *out) {
    std::memset(out, 0, sizeof *out);
    out->entities = uint32_t(a->a.nodes.size() + 1);
    out->meshes = uint32_t(a->a.meshes.size());
    out->materials = uint32_t(a->a.mats.size());
    out->textures = uint32_t(a->a.images.size());
    for (const ftasset::Mesh &m : a->a.meshes) out->triangles += uint32_t(m.idx.size() / 3);
    bool any = false;
    const auto world = ftasset::World(a->a);
    for (size_t i = 0; i < a->a.nodes.size(); ++i) {
        const ftasset::Node &n = a->a.nodes[i];
        if (n.mesh < 0) continue;
        const float *w = world[i].data();
        const std::vector<float> &pos = a->a.meshes[n.mesh].pos;
        for (size_t v = 0; v + 2 < pos.size(); v += 3) {
            for (int r = 0; r < 3; ++r) {
                const float x = w[r * 4] * pos[v] + w[r * 4 + 1] * pos[v + 1] + w[r * 4 + 2] * pos[v + 2] + w[r * 4 + 3];
                if (!any || x < out->lo[r]) out->lo[r] = x;
                if (!any || x > out->hi[r]) out->hi[r] = x;
            }
            any = true;
        }
    }
}

uint32_t fts_asset_send(fts_conn *c, const fts_asset *asset, uint32_t scene, uint32_t parent, struct fts_ids *ids) {
    const ftasset::Asset &a = asset->a;
    if (!c || !ids || !scene || !ids->entity || !ids->mesh || !ids->texture || !ids->material) return errno = EINVAL, 0;
    const uint32_t tex0 = ids->texture, mat0 = ids->material, mesh0 = ids->mesh, ent0 = ids->entity;
    for (size_t i = 0; i < a.images.size(); ++i) {
        const ftasset::Image &im = a.images[i];
        if (fts_texture(c, tex0 + uint32_t(i), uint32_t(im.width), uint32_t(im.height), im.srgb ? FT_RGBA8_SRGB : FT_RGBA8_LINEAR, im.rgba.data()))
            return 0;
    }
    const auto tex = [&](uint32_t t) { return t ? tex0 + t - 1 : 0; };
    for (size_t i = 0; i < a.mats.size(); ++i) {
        ft_material m = a.mats[i];
        m.id = mat0 + uint32_t(i);
        m.base_tex = tex(m.base_tex), m.emissive_tex = tex(m.emissive_tex), m.normal_tex = tex(m.normal_tex), m.mr_tex = tex(m.mr_tex);
        if (fts_material(c, &m)) return 0;
    }
    for (size_t i = 0; i < a.meshes.size(); ++i) {
        const ftasset::Mesh &m = a.meshes[i];
        if (fts_mesh(c, mesh0 + uint32_t(i), uint32_t(m.pos.size() / 3), m.pos.data(), m.nrm.empty() ? nullptr : m.nrm.data(),
                     m.uv.empty() ? nullptr : m.uv.data(), uint32_t(m.idx.size()), m.idx.data(), uint32_t(m.parts.size()), m.parts.data()))
            return 0;
    }
    if (fts_entity(c, ent0, scene, parent, "model") || fts_transform(c, ent0, a.root)) return 0;
    for (size_t i = 0; i < a.nodes.size(); ++i) {
        const ftasset::Node &n = a.nodes[i];
        const uint32_t id = ent0 + 1 + uint32_t(i);
        if (fts_entity(c, id, scene, n.parent < 0 ? ent0 : ent0 + 1 + uint32_t(n.parent), n.name.c_str()) || fts_transform(c, id, n.m)) return 0;
        if (n.mesh >= 0) {
            uint32_t mats[FT_MAX_MODEL_MATERIALS];
            for (size_t s = 0; s < n.mats.size(); ++s) mats[s] = mat0 + n.mats[s];
            if (fts_model(c, id, mesh0 + uint32_t(n.mesh), uint32_t(n.mats.size()), mats)) return 0;
        }
    }
    ids->texture += uint32_t(a.images.size()), ids->material += uint32_t(a.mats.size());
    ids->mesh += uint32_t(a.meshes.size()), ids->entity += uint32_t(a.nodes.size() + 1);
    return ent0;
}

void fts_asset_root(const fts_asset *a, float m[12]) { std::memcpy(m, a->a.root, sizeof a->a.root); }

int fts_asset_image(const fts_asset *a, uint32_t i, struct fts_asset_image *out) {
    if (i >= a->a.images.size()) return errno = EINVAL, -1;
    const ftasset::Image &im = a->a.images[i];
    *out = {uint32_t(im.width), uint32_t(im.height), uint32_t(im.srgb ? FT_RGBA8_SRGB : FT_RGBA8_LINEAR), im.rgba.data()};
    return 0;
}

int fts_asset_mesh(const fts_asset *a, uint32_t i, struct fts_asset_mesh *out) {
    if (i >= a->a.meshes.size()) return errno = EINVAL, -1;
    const ftasset::Mesh &m = a->a.meshes[i];
    *out = {uint32_t(m.pos.size() / 3), uint32_t(m.idx.size()), uint32_t(m.parts.size()), m.pos.data(), m.nrm.empty() ? nullptr : m.nrm.data(),
            m.uv.empty() ? nullptr : m.uv.data(), m.idx.data(), m.parts.data()};
    return 0;
}

int fts_asset_material(const fts_asset *a, uint32_t i, struct ft_material *out) {
    if (i >= a->a.mats.size()) return errno = EINVAL, -1;
    *out = a->a.mats[i];
    out->id = 0;
    return 0;
}

int fts_asset_node(const fts_asset *a, uint32_t i, struct fts_asset_node *out) {
    if (i >= a->a.nodes.size()) return errno = EINVAL, -1;
    const ftasset::Node &n = a->a.nodes[i];
    out->name = n.name.c_str(), out->parent = n.parent, out->mesh = n.mesh;
    std::memcpy(out->m, n.m, sizeof n.m);
    out->materials = uint32_t(n.mats.size()), out->mats = n.mats.data();
    out->input = n.input, out->collides = n.collides, out->shape = n.shape;
    std::memcpy(out->lo, n.lo, sizeof n.lo), std::memcpy(out->hi, n.hi, sizeof n.hi);
    return 0;
}

int fts_image_load(const char *path, struct fts_asset_image *out, char *err, size_t err_size) {
    if (err && err_size) err[0] = 0;
    *out = {};
    std::vector<uint8_t> bytes;
    ftasset::Image im;
    if (!path || !ftasset::ReadFile(path, size_t(256) << 20, bytes)) {
        if (err) std::snprintf(err, err_size, "%s: can't read it", path ? path : "(null)");
        return -1;
    }
    if (!ftasset::DecodeImage(bytes.data(), bytes.size(), im)) {
        if (err) std::snprintf(err, err_size, "%s: not a PNG or JPEG", path);
        return -1;
    }
    auto *rgba = static_cast<uint8_t *>(std::malloc(im.rgba.size()));
    if (!rgba) {
        if (err) std::snprintf(err, err_size, "out of memory");
        return -1;
    }
    std::memcpy(rgba, im.rgba.data(), im.rgba.size());
    *out = {uint32_t(im.width), uint32_t(im.height), uint32_t(FT_RGBA8_SRGB), rgba};
    return 0;
}

}  // extern "C"
