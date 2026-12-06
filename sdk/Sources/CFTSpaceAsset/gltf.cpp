// glTF and GLB models (asset.h), read with cgltf: the default scene's nodes, each mesh's triangle
// primitives as the parts of one mesh, metallic-roughness materials and their PNG and JPEG
// textures. glTF is already metres, +y up, with UVs from the top left as the protocol takes them.
#include "asset.h"

#define CGLTF_IMPLEMENTATION
#include "cgltf.h"

#include <cstdlib>
#include <cstring>
#include <map>
#include <utility>

namespace ftasset {

namespace {

constexpr size_t kMaxFile = size_t(256) << 20;

class Reader {
public:
    Reader(const cgltf_data *d, std::string folder, Asset &out) : d_(d), folder_(std::move(folder)), out_(out) {}

    bool Read(std::string &err) {
        const cgltf_scene *scene = d_->scene ? d_->scene : d_->scenes_count ? &d_->scenes[0] : nullptr;
        if (scene) {
            for (size_t i = 0; i < scene->nodes_count; ++i)
                if (!AddNode(scene->nodes[i], -1, err)) return false;
        } else {
            for (size_t i = 0; i < d_->nodes_count; ++i)
                if (!d_->nodes[i].parent && !AddNode(&d_->nodes[i], -1, err)) return false;
        }
        return true;
    }

private:
    bool AddNode(const cgltf_node *n, int parent, std::string &err) {
        if (out_.nodes.size() >= FT_MAX_ENTITIES / 2) return err = "too many nodes", false;
        Node node;
        node.name = n->name ? n->name : "";
        node.parent = parent;
        float m[16];
        cgltf_node_transform_local(n, m);   // column-major
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c) node.m[r * 4 + c] = m[c * 4 + r];
        if (n->mesh && !MeshOf(n->mesh, node, err)) return false;
        const int self = int(out_.nodes.size());
        out_.nodes.push_back(std::move(node));
        for (size_t i = 0; i < n->children_count; ++i)
            if (!AddNode(n->children[i], self, err)) return false;
        return true;
    }

    bool MeshOf(const cgltf_mesh *gm, Node &node, std::string &err) {
        auto it = meshes_.find(gm);
        if (it == meshes_.end()) {
            Mesh mesh;
            std::vector<uint32_t> mats;
            normalsMissing_ = false;
            for (size_t p = 0; p < gm->primitives_count; ++p) {
                const cgltf_primitive &prim = gm->primitives[p];
                if (prim.type != cgltf_primitive_type_triangles || prim.has_draco_mesh_compression) continue;
                if (!AddPrimitive(prim, uint32_t(mats.size()), mesh, err)) return false;
                mats.push_back(MaterialOf(prim.material));
            }
            if (mesh.idx.empty()) {
                it = meshes_.emplace(gm, std::make_pair(-1, mats)).first;
            } else {
                if (normalsMissing_) ComputeNormals(mesh);   // over the authored ones too: one rule for the mesh
                out_.meshes.push_back(std::move(mesh));
                it = meshes_.emplace(gm, std::make_pair(int(out_.meshes.size()) - 1, mats)).first;
            }
        }
        node.mesh = it->second.first;
        node.mats = it->second.second;
        if (node.mesh < 0) node.mats.clear();
        return true;
    }

    // One primitive's vertices after the mesh's so far, as the part in `slot`.
    bool AddPrimitive(const cgltf_primitive &prim, uint32_t slot, Mesh &mesh, std::string &err) {
        const cgltf_accessor *pos = nullptr, *nrm = nullptr, *uv = nullptr;
        for (size_t a = 0; a < prim.attributes_count; ++a) {
            const cgltf_attribute &at = prim.attributes[a];
            if (at.type == cgltf_attribute_type_position) pos = at.data;
            else if (at.type == cgltf_attribute_type_normal) nrm = at.data;
            else if (at.type == cgltf_attribute_type_texcoord && at.index == 0) uv = at.data;
        }
        if (!pos || pos->count == 0) return true;
        if (slot >= FT_MAX_MESH_PARTS) return err = "a mesh of more than " + std::to_string(FT_MAX_MESH_PARTS) + " primitives", false;
        const size_t base = mesh.pos.size() / 3, count = pos->count;
        if (base + count > FT_MAX_MESH_VERTICES) return err = "a mesh of more than " + std::to_string(FT_MAX_MESH_VERTICES) + " vertices", false;
        for (size_t i = 0; i < count; ++i) {
            float p[3] = {}, n[3] = {0, 1, 0}, t[2] = {};
            if (!cgltf_accessor_read_float(pos, i, p, 3)) return err = "a position it can't read", false;
            if (nrm) cgltf_accessor_read_float(nrm, i, n, 3);
            if (uv) cgltf_accessor_read_float(uv, i, t, 2);
            mesh.pos.insert(mesh.pos.end(), p, p + 3);
            mesh.nrm.insert(mesh.nrm.end(), n, n + 3);
            mesh.uv.insert(mesh.uv.end(), t, t + 2);
        }
        const uint32_t first = uint32_t(mesh.idx.size());
        if (prim.indices) {
            for (size_t i = 0; i + 2 < prim.indices->count; i += 3) {
                uint32_t tri[3];
                for (int k = 0; k < 3; ++k) {
                    const size_t v = cgltf_accessor_read_index(prim.indices, i + k);
                    if (v >= count) return err = "an index past its vertices", false;
                    tri[k] = uint32_t(base + v);
                }
                mesh.idx.insert(mesh.idx.end(), tri, tri + 3);
            }
        } else {
            for (size_t i = 0; i + 2 < count; i += 3)
                for (int k = 0; k < 3; ++k) mesh.idx.push_back(uint32_t(base + i + k));
        }
        if (!nrm) normalsMissing_ = true;
        mesh.parts.push_back({first, uint32_t(mesh.idx.size()) - first, slot});
        return true;
    }

    uint32_t MaterialOf(const cgltf_material *gm) {
        auto it = mats_.find(gm);
        if (it != mats_.end()) return it->second;
        ft_material m = DefaultMaterial(1, 1, 1);
        if (gm) {
            if (gm->has_pbr_metallic_roughness) {
                const cgltf_pbr_metallic_roughness &pbr = gm->pbr_metallic_roughness;
                std::memcpy(m.base, pbr.base_color_factor, sizeof m.base);
                m.metallic = pbr.metallic_factor, m.roughness = pbr.roughness_factor;
                m.base_tex = ImageOf(pbr.base_color_texture.texture, true);
                m.mr_tex = ImageOf(pbr.metallic_roughness_texture.texture, false);
            }
            std::memcpy(m.emissive, gm->emissive_factor, sizeof m.emissive);
            if (gm->has_emissive_strength)
                for (float &e : m.emissive) e *= gm->emissive_strength.emissive_strength;
            m.emissive_tex = ImageOf(gm->emissive_texture.texture, true);
            m.normal_tex = ImageOf(gm->normal_texture.texture, false);
            if (m.normal_tex) m.normal_scale = gm->normal_texture.scale;
            if (gm->alpha_mode == cgltf_alpha_mode_blend) m.flags |= FT_MAT_BLEND;
            if (gm->alpha_mode == cgltf_alpha_mode_mask) m.flags |= FT_MAT_MASK, m.cutoff = gm->alpha_cutoff;
            if (gm->double_sided) m.flags |= FT_MAT_DOUBLE_SIDED;
            if (gm->unlit) m.flags |= FT_MAT_UNLIT;
        } else {
            m.roughness = 1;   // glTF's default material, but not metal: that would show black here
        }
        out_.mats.push_back(m);
        return mats_[gm] = uint32_t(out_.mats.size() - 1);
    }

    // The texture's picture as an image index + 1, or 0 when there's none or it can't be read.
    uint32_t ImageOf(const cgltf_texture *t, bool srgb) {
        if (!t || !t->image) return 0;
        const auto key = std::make_pair(static_cast<const cgltf_image *>(t->image), srgb);
        auto it = images_.find(key);
        if (it != images_.end()) return it->second;
        const cgltf_image *gi = t->image;
        Image im;
        bool ok = false;
        if (gi->buffer_view && gi->buffer_view->buffer && gi->buffer_view->buffer->data) {
            const uint8_t *data = static_cast<const uint8_t *>(gi->buffer_view->buffer->data) + gi->buffer_view->offset;
            ok = DecodeImage(data, gi->buffer_view->size, im);
        } else if (gi->uri && std::strncmp(gi->uri, "data:", 5) == 0) {
            const char *comma = std::strchr(gi->uri, ',');
            if (comma && std::strstr(gi->uri, ";base64,") && std::strstr(gi->uri, ";base64,") < comma + 1) {
                const size_t chars = std::strlen(comma + 1), size = chars / 4 * 3;
                void *bytes = nullptr;
                cgltf_options opts{};
                if (cgltf_load_buffer_base64(&opts, size, comma + 1, &bytes) == cgltf_result_success) {
                    // padding makes the true size up to two less; stb stops at the image's end
                    ok = DecodeImage(static_cast<const uint8_t *>(bytes), size, im);
                    std::free(bytes);
                }
            }
        } else if (gi->uri) {
            std::string name = gi->uri;
            cgltf_decode_uri(&name[0]);
            name.resize(std::strlen(name.c_str()));
            std::vector<uint8_t> bytes;
            ok = InsideFolder(name) && ReadFile(folder_ + "/" + name, kMaxFile, bytes) && DecodeImage(bytes.data(), bytes.size(), im);
        }
        uint32_t index = 0;
        if (ok) {
            im.srgb = srgb;
            out_.images.push_back(std::move(im));
            index = uint32_t(out_.images.size());
        }
        return images_[key] = index;
    }

    const cgltf_data *d_;
    std::string folder_;
    Asset &out_;
    std::map<const cgltf_mesh *, std::pair<int, std::vector<uint32_t>>> meshes_;
    std::map<const cgltf_material *, uint32_t> mats_;
    std::map<std::pair<const cgltf_image *, bool>, uint32_t> images_;
    bool normalsMissing_ = false;
};

}  // namespace

bool LoadGltf(const std::string &path, Asset &out, std::string &err) {
    out = Asset();
    cgltf_options opts{};
    cgltf_data *d = nullptr;
    if (cgltf_parse_file(&opts, path.c_str(), &d) != cgltf_result_success) return err = "not a glTF file it can read", false;
    struct Free {
        cgltf_data *d;
        ~Free() { cgltf_free(d); }
    } freeLater{d};
    for (size_t i = 0; i < d->buffers_count; ++i) {
        const char *uri = d->buffers[i].uri;
        if (uri && std::strncmp(uri, "data:", 5) != 0) {
            std::string name = uri;
            cgltf_decode_uri(&name[0]);
            name.resize(std::strlen(name.c_str()));
            if (!InsideFolder(name)) return err = "a buffer outside its folder (" + name + ")", false;
        }
    }
    if (cgltf_load_buffers(&opts, d, path.c_str()) != cgltf_result_success) return err = "a buffer it can't read", false;
    if (cgltf_validate(d) != cgltf_result_success) return err = "a glTF file that doesn't hold together", false;
    const size_t slash = path.find_last_of('/');
    Reader r(d, slash == std::string::npos ? "." : path.substr(0, slash), out);
    return r.Read(err);
}

}  // namespace ftasset
