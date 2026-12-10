// USD models (asset.h): .usd, .usda, .usdc and .usdz, read and composed with lightusd and turned
// into triangle meshes and preview-surface materials by its Tydra converter. Textures come from
// inside the .usdz, or from files in the model's folder, decoded here (Tydra leaves pixels to
// its caller). USD's metersPerUnit and upAxis become the model root's transform; its UVs start
// at the bottom left, so they're turned to the protocol's top left.
#include "asset.h"

#include "next/layer/prim-spec.hh"
#include "next/reader/usdz-reader.hh"
#include "next/stage/stage-session.hh"
#include "tydra/next/render-converter.hh"
#include "tydra/next/render-data.hh"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace ftasset {

namespace {

namespace tn = ::lightusd::next;
namespace tyn = ::lightusd::tydra::next;

constexpr size_t kMaxFile = size_t(256) << 20;

std::string Lower(std::string s) {
    for (char &c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool EndsWithPath(const std::string &s, const std::string &tail) {
    if (tail.empty() || tail.size() > s.size() || s.compare(s.size() - tail.size(), tail.size(), tail) != 0) return false;
    if (s.size() == tail.size()) return true;
    const char before = s[s.size() - tail.size() - 1];
    return before == '/' || before == '[';
}

// A texture's bytes, by the path the converter resolved: an entry of the .usdz, or a file inside
// the model's folder (never anywhere else on the disk).
class Bytes {
public:
    bool Open(const std::string &path) {
        char *real = realpath(path.c_str(), nullptr);
        if (real) {
            const std::string r = real;
            std::free(real);
            folder_ = r.substr(0, r.find_last_of('/'));
        }
        if (Lower(path.substr(path.size() > 5 ? path.size() - 5 : 0)) != ".usdz") return true;
        tn::USDZReadOptions opts;
        zip_ = std::make_unique<tn::USDZReader>();
        return zip_->OpenFile(path, opts);
    }

    bool Read(std::string resolved, std::vector<uint8_t> &out) const {
        if (!resolved.empty() && resolved.back() == ']' && resolved.find('[') != std::string::npos) {
            // "package.usdz[file]": a file of the model's own package, or of one the model refers to
            const size_t open = resolved.rfind('[');
            const std::string package = resolved.substr(0, open);
            resolved = resolved.substr(open + 1, resolved.size() - open - 2);
            if (!zip_) {
                const std::string path = Inside(package);
                tn::USDZReader other;
                return !path.empty() && other.OpenFile(path, tn::USDZReadOptions()) && Entry(other, resolved, out);
            }
        }
        if (zip_ && Entry(*zip_, resolved, out)) return true;
        const std::string path = Inside(resolved);
        return !path.empty() && ReadFile(path, kMaxFile, out);
    }

private:
    static bool Entry(const tn::USDZReader &zip, const std::string &file, std::vector<uint8_t> &out) {
        for (size_t i = 0; i < zip.NumEntries(); ++i) {
            const std::string &name = zip.EntryName(i);
            if (file != name && !EndsWithPath(file, name)) continue;
            const uint8_t *data = zip.EntryData(i);
            const size_t size = zip.EntrySize(i);
            if (!data || !size || size > kMaxFile) return false;
            out.assign(data, data + size);
            return true;
        }
        return false;
    }

    // Where a file the model names is, if it's in the model's folder: empty when it isn't.
    std::string Inside(std::string file) const {
        if (folder_.empty()) return "";
        if (file.empty() || file[0] != '/') {
            if (!InsideFolder(file)) return "";
            file = folder_ + "/" + file;
        }
        char *real = realpath(file.c_str(), nullptr);
        if (!real) return "";
        const std::string r = real;
        std::free(real);
        return r.compare(0, folder_.size() + 1, folder_ + "/") == 0 ? r : "";
    }

    std::string folder_;
    std::unique_ptr<tn::USDZReader> zip_;
};

struct Key {
    uint32_t p, n, t;
    bool operator==(const Key &o) const { return p == o.p && n == o.n && t == o.t; }
};
struct KeyHash {
    size_t operator()(const Key &k) const { return (size_t(k.p) * 0x9E3779B1u) ^ (size_t(k.n) * 0x85EBCA77u) ^ (size_t(k.t) * 0xC2B2AE3Du); }
};

uint8_t Channel(const uint8_t *px, tyn::RenderTexture::Channel c) {
    switch (c) {
        case tyn::RenderTexture::Channel::G: return px[1];
        case tyn::RenderTexture::Channel::B: return px[2];
        case tyn::RenderTexture::Channel::A: return px[3];
        default: return px[0];
    }
}

// The components Reality Composer Pro gave a prim that the SDK acts on: an input target, and a
// collider of a shape centred on it.
struct Component {
    bool input = false, collides = false;
    float half[3] = {};
    uint32_t shape = 0;
};

std::string Token(const tn::UsdPrim &p, const char *name) {
    const tn::Value *v = p.GetPropertyValue(name);
    return v ? std::string(v->as_token()) : std::string();
}

float Number(const tn::UsdPrim &p, const char *name) {
    const tn::Value *v = p.GetPropertyValue(name);
    float out = 0;
    return v && v->to_float(&out) ? out : 0;
}

// Each prim's components, by its path: a RealityKitComponent is a child of the prim it's on.
std::map<std::string, Component> Components(const tn::Stage &stage) {
    std::map<std::string, Component> out;
    stage.Traverse([&](const tn::UsdPrim &p) {
        if (p.GetTypeName() != "RealityKitComponent") return true;
        const std::string path = p.GetPath().str(), id = Token(p, "info:id"), owner = path.substr(0, path.find_last_of('/'));
        if (id == "RealityKit.InputTarget") {
            out[owner].input = true;
        } else if (id == "RealityKit.Collider") {
            const tn::UsdPrim shape = p.GetChild("Shape");
            if (!shape) return true;
            const std::string kind = Token(shape, "shapeType");
            Component &c = out[owner];
            const float r = Number(shape, "radius");
            float extent[3] = {};
            if (const tn::Value *v = shape.GetPropertyValue("extent")) v->to_float3(extent);
            if (kind == "Sphere") c.half[0] = c.half[1] = c.half[2] = r, c.shape = FT_IN_ROUND;
            else if (kind == "Capsule") c.half[0] = c.half[2] = r, c.half[1] = std::max(Number(shape, "height") / 2, r), c.shape = FT_IN_CAPSULE;
            else for (int k = 0; k < 3; ++k) c.half[k] = extent[k] / 2;
            c.collides = c.half[0] > 0 && c.half[1] > 0 && c.half[2] > 0;
        }
        return true;
    });
    return out;
}

// Reality Composer Pro's materials are node graphs, and Tydra takes one picture for each input of
// a surface: the first it comes to, up the graph's inputs. Two kinds of graph send it wrong, so
// they're cut down here first:
// - a blend of two colours (screen, mix and the rest): the one underneath is the surface's
//   colour and the one over it a detail (Apple's Earth has its clouds there)
// - a glow worked out from which way the surface faces, such as city lights on the night side:
//   without the sum, it'd glow all over
class Graphs {
public:
    explicit Graphs(tn::Stage &stage) : stage_(stage) {}

    void CutDown() {
        std::vector<tn::UsdPrim> shaders;
        stage_.Traverse([&](const tn::UsdPrim &p) {
            if (p.GetTypeName() == "Shader") shaders.push_back(p);
            return true;
        });
        for (const tn::UsdPrim &p : shaders) {
            const tn::PrimSpec *spec = p.GetPrimSpec();
            if (!spec) continue;
            const auto *bg = spec->connection("inputs:bg"), *fg = spec->connection("inputs:fg");
            if (bg && fg && !bg->empty() && !fg->empty() && Reaches(p, "inputs:bg", IsPicture)) Set(spec, "inputs:fg", *bg);
            const auto *glow = spec->connection("inputs:emissiveColor");
            if (glow && !glow->empty() && Reaches(p, "inputs:emissiveColor", IsFacing)) Set(spec, "inputs:emissiveColor", {});
        }
    }

private:
    static bool IsPicture(const std::string &id) { return id.rfind("ND_image", 0) == 0 || id.rfind("ND_tiledimage", 0) == 0 || id == "UsdUVTexture"; }
    static bool IsFacing(const std::string &id) {
        return id.rfind("ND_normal_", 0) == 0 || id.rfind("ND_viewdirection", 0) == 0 || id.rfind("ND_realitykit_viewdirection", 0) == 0;
    }

    // The stage is this model's alone, though it hands its prims out const.
    static void Set(const tn::PrimSpec *spec, const char *input, std::vector<tn::Path> to) {
        const_cast<tn::PrimSpec *>(spec)->set_connection_targets(input, std::move(to));
    }

    // Whether what's connected to a prim's input, or to theirs in turn, has a node `is` says yes to.
    bool Reaches(const tn::UsdPrim &p, const std::string &input, bool (*is)(const std::string &)) const {
        std::set<std::string> seen;
        std::vector<tn::Path> todo;
        const auto add = [&](const tn::PrimSpec *s, const std::string &prop) {
            if (const auto *c = s ? s->connection(prop) : nullptr) todo.insert(todo.end(), c->begin(), c->end());
        };
        add(p.GetPrimSpec(), input);
        while (!todo.empty()) {
            const std::string path = todo.back().str();
            todo.pop_back();
            if (!seen.insert(path).second) continue;
            const size_t dot = path.rfind('.');
            const tn::UsdPrim from = stage_.GetPrimAtPath(path.substr(0, dot));
            if (!from) continue;
            if (from.GetTypeName() == "Shader") {
                if (is(Token(from, "info:id"))) return true;
                for (const std::string &prop : from.GetPropertyNames())
                    if (prop.rfind("inputs:", 0) == 0) add(from.GetPrimSpec(), prop);
            } else if (dot != std::string::npos) {   // a node graph's, or the material's, own input or output
                add(from.GetPrimSpec(), path.substr(dot + 1));
            }
        }
        return false;
    }

    tn::Stage &stage_;
};

class Converter {
public:
    Converter(const tyn::RenderScene &s, const std::map<std::string, Component> &components, Asset &out)
        : s_(s), components_(components), out_(out) {}

    bool Run(std::string &err) {
        const float mpu = s_.meters_per_unit > 0 ? s_.meters_per_unit : 1;
        if (s_.up_axis == tyn::RenderScene::UpAxis::Z) {
            const float r[12] = {mpu, 0, 0, 0, 0, 0, mpu, 0, 0, -mpu, 0, 0};   // +z up -> +y up
            std::memcpy(out_.root, r, sizeof r);
        } else {
            const float r[12] = {mpu, 0, 0, 0, 0, mpu, 0, 0, 0, 0, mpu, 0};
            std::memcpy(out_.root, r, sizeof r);
        }
        meshes_.assign(s_.meshes.size(), {-1, {}});
        for (size_t i = 0; i < s_.nodes.size(); ++i)
            if (s_.nodes[i].parent_id < 0 && !Add(int(i), -1, 0, err)) return false;
        return true;
    }

private:
    bool Add(int index, int parent, int depth, std::string &err) {
        const tyn::SceneNode &sn = s_.nodes[size_t(index)];
        if (!sn.visible) return true;
        if (depth > 256) return err = "nodes nested too deep", false;
        if (out_.nodes.size() >= FT_MAX_ENTITIES / 2) return err = "too many nodes", false;
        Node n;
        n.name = sn.name;
        n.parent = parent;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c) n.m[r * 4 + c] = sn.local_transform.m[c * 4 + r];   // USD's row vectors
        if (const auto c = components_.find(sn.prim_path); c != components_.end()) {
            n.input = c->second.input, n.collides = c->second.collides, n.shape = c->second.shape;
            for (int k = 0; k < 3; ++k) n.lo[k] = -c->second.half[k], n.hi[k] = c->second.half[k];
        }
        if (sn.type == tyn::NodeType::Mesh && sn.data_id >= 0 && size_t(sn.data_id) < s_.meshes.size()) {
            if (!MeshOf(size_t(sn.data_id), n, err)) return false;
        }
        const int self = int(out_.nodes.size());
        out_.nodes.push_back(std::move(n));
        for (int32_t child : sn.children)
            if (child >= 0 && size_t(child) < s_.nodes.size() && child != index && !Add(child, self, depth + 1, err)) return false;
        return true;
    }

    bool MeshOf(size_t id, Node &node, std::string &err) {
        if (meshes_[id].first == -2) return true;   // tried, nothing to draw
        if (meshes_[id].first < 0) {
            Mesh m;
            std::vector<uint32_t> mats;
            if (!Convert(s_.meshes[id], m, mats, err)) return false;
            if (m.idx.empty()) {
                meshes_[id].first = -2;
                return true;
            }
            out_.meshes.push_back(std::move(m));
            meshes_[id] = {int(out_.meshes.size()) - 1, mats};
        }
        node.mesh = meshes_[id].first;
        node.mats = meshes_[id].second;
        return true;
    }

    bool Convert(const tyn::RenderMesh &rm, Mesh &m, std::vector<uint32_t> &slots, std::string &err) {
        const std::vector<float> points = rm.points.flatten(), normals = rm.normals.flatten(), uvs = rm.texcoords_0.flatten();
        std::vector<uint32_t> corners = rm.triangulated_indices.flatten(), fv = rm.triangulated_face_vertex_indices.flatten();
        const std::vector<uint32_t> &offsets = rm.face_triangle_offsets;
        if (corners.empty()) {   // already triangles: every face of three
            const std::vector<uint32_t> counts = rm.face_vertex_counts.flatten(), idx = rm.face_vertex_indices.flatten();
            size_t at = 0;
            for (uint32_t c : counts) {
                if (at + c > idx.size()) return err = "a mesh whose faces run past its indices", false;
                for (uint32_t k = 1; c >= 3 && k + 1 < c; ++k)
                    for (uint32_t v : {0u, k, k + 1}) corners.push_back(idx[at + v]), fv.push_back(uint32_t(at + v));
                at += c;
            }
        }
        const size_t npoints = points.size() / 3, ntri = corners.size() / 3;
        if (ntri == 0 || npoints == 0) return true;
        const auto faceOf = [&](size_t tri) -> uint32_t {
            if (offsets.size() < 2) return uint32_t(tri);
            return uint32_t(std::upper_bound(offsets.begin(), offsets.end(), uint32_t(tri)) - offsets.begin() - 1);
        };
        const auto at = [&](tyn::Interpolation in, size_t point, size_t corner, size_t face, size_t have) -> uint32_t {
            size_t i = point;
            if (in == tyn::Interpolation::FaceVarying) i = corner;
            else if (in == tyn::Interpolation::Uniform) i = face;
            else if (in == tyn::Interpolation::Constant) i = 0;
            return i < have ? uint32_t(i) : UINT32_MAX;
        };
        // which material each triangle has: the mesh's, or a GeomSubset's (in triangle space)
        std::vector<int32_t> triMat(ntri, rm.material_id);
        for (const auto &sub : rm.material_subsets)
            for (size_t t = sub.face_start; t < size_t(sub.face_start) + sub.face_count && t < ntri; ++t) triMat[t] = sub.material_id;
        std::vector<int32_t> used;
        for (int32_t mat : triMat)
            if (std::find(used.begin(), used.end(), mat) == used.end()) used.push_back(mat);
        if (used.size() > FT_MAX_MESH_PARTS) return err = rm.prim_path + ": more than " + std::to_string(FT_MAX_MESH_PARTS) + " materials", false;

        std::unordered_map<Key, uint32_t, KeyHash> seen;
        const bool hasN = !normals.empty(), hasT = !uvs.empty();
        for (size_t slot = 0; slot < used.size(); ++slot) {
            const uint32_t first = uint32_t(m.idx.size());
            for (size_t t = 0; t < ntri; ++t) {
                if (triMat[t] != used[slot]) continue;
                const uint32_t face = faceOf(t);
                for (int k = 0; k < 3; ++k) {
                    const size_t c = t * 3 + k, p = corners[c], f = c < fv.size() ? fv[c] : c;
                    if (p >= npoints) return err = rm.prim_path + ": an index past its points", false;
                    const Key key{uint32_t(p), hasN ? at(rm.normals_interp, p, f, face, normals.size() / 3) : 0,
                                  hasT ? at(rm.texcoords_0_interp, p, f, face, uvs.size() / 2) : 0};
                    auto it = seen.find(key);
                    if (it == seen.end()) {
                        const uint32_t v = uint32_t(m.pos.size() / 3);
                        if (v >= FT_MAX_MESH_VERTICES) return err = rm.prim_path + ": more than " + std::to_string(FT_MAX_MESH_VERTICES) + " vertices", false;
                        m.pos.insert(m.pos.end(), &points[p * 3], &points[p * 3] + 3);
                        if (hasN && key.n != UINT32_MAX) m.nrm.insert(m.nrm.end(), &normals[key.n * 3], &normals[key.n * 3] + 3);
                        else m.nrm.insert(m.nrm.end(), {0.0f, 0.0f, 0.0f});
                        if (hasT && key.t != UINT32_MAX) m.uv.insert(m.uv.end(), {uvs[key.t * 2], 1 - uvs[key.t * 2 + 1]});
                        else m.uv.insert(m.uv.end(), {0.0f, 0.0f});
                        it = seen.emplace(key, v).first;
                    }
                    m.idx.push_back(it->second);
                }
            }
            m.parts.push_back({first, uint32_t(m.idx.size()) - first, uint32_t(slot)});
            slots.push_back(MaterialOf(used[slot], rm));
        }
        if (!hasN) ComputeNormals(m);
        return true;
    }

    // ---- materials ----

    uint32_t MaterialOf(int32_t id, const tyn::RenderMesh &rm) {
        const bool twoSided = rm.double_sided;
        if (id < 0 || size_t(id) >= s_.materials.size()) {
            // no material: a constant displayColor, or USD's grey
            float c[3] = {0.18f, 0.18f, 0.18f};
            if (rm.colors_interp == tyn::Interpolation::Constant && rm.colors.size() >= 3)
                for (int k = 0; k < 3; ++k) c[k] = rm.colors[size_t(k)];
            const auto key = std::make_tuple(int(c[0] * 4096), int(c[1] * 4096), int(c[2] * 4096), twoSided);
            auto it = plain_.find(key);
            if (it != plain_.end()) return it->second;
            ft_material m = DefaultMaterial(c[0], c[1], c[2]);
            if (twoSided) m.flags |= FT_MAT_DOUBLE_SIDED;
            out_.mats.push_back(m);
            return plain_[key] = uint32_t(out_.mats.size() - 1);
        }
        const auto key = std::make_pair(id, twoSided);
        auto it = mats_.find(key);
        if (it != mats_.end()) return it->second;
        ft_material m = Material(s_.materials[size_t(id)]);
        if (twoSided) m.flags |= FT_MAT_DOUBLE_SIDED;
        out_.mats.push_back(m);
        return mats_[key] = uint32_t(out_.mats.size() - 1);
    }

    ft_material Material(const tyn::RenderMaterial &rmat) {
        ft_material m = DefaultMaterial();
        if (rmat.double_sided) m.flags |= FT_MAT_DOUBLE_SIDED;
        if (rmat.preview_surface) {
            const tyn::PreviewSurfaceShader &ps = *rmat.preview_surface;
            Colour(ps.diffuse_color, m.base, m.base_tex);
            Colour(ps.emissive_color, m.emissive, m.emissive_tex);
            m.metallic = ps.metallic.value.x, m.roughness = ps.roughness.value.x;
            if (ps.metallic.is_texture() || ps.roughness.is_texture()) m.mr_tex = MetalRough(ps.metallic, ps.roughness, m.metallic, m.roughness);
            if (ps.normal.is_texture()) m.normal_tex = Data(ps.normal.texture_id);
            m.base[3] = ps.opacity.value.x;
            if (ps.opacity.is_texture()) m.base_tex = WithAlpha(ps.diffuse_color, ps.opacity, m.base), m.base[3] = 1;
            const bool cut = ps.opacity_threshold.value.x > 0;
            if (cut) m.flags |= FT_MAT_MASK, m.cutoff = ps.opacity_threshold.value.x;
            else if (m.base[3] < 1 || ps.opacity.is_texture()) m.flags |= FT_MAT_BLEND;
        } else if (rmat.openpbr) {
            const tyn::OpenPBRSurfaceShader &op = *rmat.openpbr;
            Colour(op.base_color, m.base, m.base_tex);
            for (int k = 0; k < 3; ++k) m.base[k] *= op.base_weight.value.x;
            m.metallic = op.base_metalness.value.x, m.roughness = op.specular_roughness.value.x;
        }
        if (rmat.alpha_mode == tyn::RenderMaterial::AlphaMode::Mask) m.flags = (m.flags & ~FT_MAT_BLEND) | FT_MAT_MASK, m.cutoff = rmat.alpha_cutoff;
        else if (rmat.alpha_mode == tyn::RenderMaterial::AlphaMode::Blend && !(m.flags & FT_MAT_MASK)) m.flags |= FT_MAT_BLEND;
        return m;
    }

    const tyn::RenderTexture *TextureOf(const tyn::ShaderParam &p) const {
        if (!p.is_texture() || size_t(p.texture_id) >= s_.textures.size()) return nullptr;
        const tyn::RenderTexture &t = s_.textures[size_t(p.texture_id)];
        if (t.image_id < 0 || size_t(t.image_id) >= s_.images.size()) return nullptr;
        const tyn::TextureImage &im = s_.images[size_t(t.image_id)];
        if (im.width == 0 || im.height == 0 || im.channels != 4 || im.data.size() != size_t(im.width) * im.height * 4) return nullptr;
        return &t;
    }

    // A colour input: its value, or its texture times the texture's scale.
    void Colour(const tyn::ShaderParam &p, float *out, uint32_t &tex) {
        const tyn::RenderTexture *t = TextureOf(p);
        if (!t) {
            out[0] = p.value.x, out[1] = p.value.y, out[2] = p.value.z;
            return;
        }
        out[0] = t->scale_value.x, out[1] = t->scale_value.y, out[2] = t->scale_value.z;
        tex = Picture(t->image_id, Lower(t->source_color_space) != "raw");
    }

    uint32_t Data(int32_t texture) {
        const tyn::ShaderParam p{texture, {}};
        const tyn::RenderTexture *t = TextureOf(p);
        return t ? Picture(t->image_id, false) : 0;
    }

    // One of the scene's decoded images as an image index + 1.
    uint32_t Picture(int32_t image, bool srgb) {
        const auto key = std::make_pair(image, srgb);
        auto it = pictures_.find(key);
        if (it != pictures_.end()) return it->second;
        const tyn::TextureImage &ti = s_.images[size_t(image)];
        Image im;
        im.width = int(ti.width), im.height = int(ti.height), im.srgb = srgb;
        im.rgba = ti.data.flatten();
        out_.images.push_back(std::move(im));
        return pictures_[key] = uint32_t(out_.images.size());
    }

    // glTF's metallic-roughness layout (roughness in G, metallic in B) from USD's two inputs, each a
    // channel of its own texture or a value. A textured input's factor becomes its texture's scale.
    uint32_t MetalRough(const tyn::ShaderParam &metal, const tyn::ShaderParam &rough, float &metallic, float &roughness) {
        const tyn::RenderTexture *tm = TextureOf(metal), *tr = TextureOf(rough);
        if (!tm && !tr) return 0;
        if (tm) metallic = tm->scale_value.x;
        if (tr) roughness = tr->scale_value.x;
        return Combine(tr, tm, [](uint8_t *o, const uint8_t *r, const tyn::RenderTexture *tr, const uint8_t *m, const tyn::RenderTexture *tm) {
            o[0] = 255, o[1] = r ? Channel(r, tr->output_channel) : 255, o[2] = m ? Channel(m, tm->output_channel) : 255, o[3] = 255;
        }, false);
    }

    // The base colour's texture (or white, its value in the factor) with opacity's channel as alpha.
    uint32_t WithAlpha(const tyn::ShaderParam &colour, const tyn::ShaderParam &opacity, float *base) {
        const tyn::RenderTexture *tc = TextureOf(colour), *to = TextureOf(opacity);
        if (!to) return tc ? Picture(tc->image_id, true) : 0;
        if (!tc) base[0] = colour.value.x, base[1] = colour.value.y, base[2] = colour.value.z;
        return Combine(tc, to, [](uint8_t *o, const uint8_t *c, const tyn::RenderTexture *, const uint8_t *a, const tyn::RenderTexture *to) {
            o[0] = c ? c[0] : 255, o[1] = c ? c[1] : 255, o[2] = c ? c[2] : 255, o[3] = a ? Channel(a, to->output_channel) : 255;
        }, true);
    }

    // A new image from up to two of the scene's, sampled nearest at the larger one's size.
    template <class Mix>
    uint32_t Combine(const tyn::RenderTexture *ta, const tyn::RenderTexture *tb, Mix mix, bool srgb) {
        const auto key = std::make_tuple(ta ? ta->image_id : -1, ta ? int(ta->output_channel) : -1, tb ? tb->image_id : -1, tb ? int(tb->output_channel) : -1, srgb);
        auto it = combined_.find(key);
        if (it != combined_.end()) return it->second;
        const tyn::TextureImage *a = ta ? &s_.images[size_t(ta->image_id)] : nullptr, *b = tb ? &s_.images[size_t(tb->image_id)] : nullptr;
        const std::vector<uint8_t> pa = a ? a->data.flatten() : std::vector<uint8_t>(), pb = b ? b->data.flatten() : std::vector<uint8_t>();
        Image im;
        im.width = int(std::max(a ? a->width : 1u, b ? b->width : 1u));
        im.height = int(std::max(a ? a->height : 1u, b ? b->height : 1u));
        im.srgb = srgb;
        im.rgba.resize(size_t(im.width) * size_t(im.height) * 4);
        const auto sample = [&](const tyn::TextureImage *t, const std::vector<uint8_t> &px, int x, int y) -> const uint8_t * {
            if (!t) return nullptr;
            const size_t sx = size_t(x) * t->width / size_t(im.width), sy = size_t(y) * t->height / size_t(im.height);
            return &px[(sy * t->width + sx) * 4];
        };
        for (int y = 0; y < im.height; ++y)
            for (int x = 0; x < im.width; ++x)
                mix(&im.rgba[(size_t(y) * size_t(im.width) + size_t(x)) * 4], sample(a, pa, x, y), ta, sample(b, pb, x, y), tb);
        out_.images.push_back(std::move(im));
        return combined_[key] = uint32_t(out_.images.size());
    }

    const tyn::RenderScene &s_;
    const std::map<std::string, Component> &components_;
    Asset &out_;
    std::vector<std::pair<int, std::vector<uint32_t>>> meshes_;   // -1 not yet, -2 nothing to draw
    std::map<std::pair<int32_t, bool>, uint32_t> mats_;
    std::map<std::tuple<int, int, int, bool>, uint32_t> plain_;
    std::map<std::pair<int32_t, bool>, uint32_t> pictures_;
    std::map<std::tuple<int, int, int, int, bool>, uint32_t> combined_;
};

}  // namespace

bool LoadUsd(const std::string &path, Asset &out, std::string &err) {
    out = Asset();
    Bytes bytes;
    if (!bytes.Open(path)) return err = "not a USDZ package it can read", false;
    tn::StageSession session;
    tn::StageSessionOptions sopts;
    sopts.execution.max_threads = 1;
    {
        // The result's snapshot shares the stage; it has to go before the stage can be taken.
        const tn::StageOperationResult opened = session.OpenFile(path, sopts);
        if (!opened.success) {
            err = !opened.error.empty() ? opened.error : session.GetError();
            if (err.empty()) err = "not a USD file it can read";
            return false;
        }
    }
    auto taken = session.CloseAndTakeStage();
    if (!taken) return err = "the stage is still held", false;
    tn::Stage stage = std::move(*taken);
    Graphs(stage).CutDown();

    tyn::ConverterConfig cfg;
    cfg.mesh.triangulate = true;
    cfg.mesh.compute_normals = true;
    cfg.mesh.compute_tangents = false;
    cfg.material.load_textures = true;
    cfg.material.allow_missing_textures = true;
    cfg.material.assign_default_material = false;
    cfg.animation.enabled = false;
    cfg.execution.max_threads = 1;
    const size_t slash = path.find_last_of('/');
    cfg.asset_base_dir = slash == std::string::npos ? "." : path.substr(0, slash);
    cfg.material.custom_texture_loader = [&bytes](const std::string &asset, tyn::TextureImage *im) -> bool {
        std::vector<uint8_t> data;
        Image pic;
        if (!bytes.Read(asset, data) || !DecodeImage(data.data(), data.size(), pic)) return false;
        im->width = uint32_t(pic.width), im->height = uint32_t(pic.height), im->channels = 4;
        im->component_type = tyn::ComponentType::UInt8;
        im->color_space = tyn::ColorSpace::Unknown;   // the authored one decides
        im->resolved_path = asset;
        return im->data.append(pic.rgba.data(), pic.rgba.size());
    };
    tyn::RenderSceneConverter converter(cfg);
    const tyn::ConvertResult result = converter.Convert(stage);
    if (!result.success) return err = result.error.empty() ? "a stage it can't turn into meshes" : result.error, false;
    const std::map<std::string, Component> components = Components(stage);
    Converter c(result.scene, components, out);
    return c.Run(err);
}

}  // namespace ftasset
