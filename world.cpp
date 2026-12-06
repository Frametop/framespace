// ft-space's apps and what they built (world.h).
#include "world.h"

#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace world {

namespace {

constexpr size_t kMaxPending = 1 << 16;   // messages waiting for a commit
constexpr int kMaxDepth = 128;            // entities under entities: the walks over them recurse

std::string Text(const char *s, size_t cap) { return std::string(s, strnlen(s, cap)); }

bool FiniteAll(const float *v, int n) {
    for (int i = 0; i < n; ++i)
        if (!std::isfinite(v[i]) || std::fabs(v[i]) > 1e6f) return false;
    return true;
}

// The bytes of a memfd: at least `want` of them, mapped read-only, then the fd closed.
class Mapped {
public:
    Mapped(int fd, size_t want) {
        struct stat st;
        if (fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && size_t(st.st_size) >= want && want > 0) {
            void *p = mmap(nullptr, want, PROT_READ, MAP_PRIVATE, fd, 0);
            if (p != MAP_FAILED) data_ = p, size_ = want;
        }
        if (fd >= 0) close(fd);
    }
    ~Mapped() {
        if (data_) munmap(data_, size_);
    }
    const uint8_t *data() const { return static_cast<const uint8_t *>(data_); }

private:
    void *data_ = nullptr;
    size_t size_ = 0;
};

}  // namespace

// ---- App ----

void App::Send(uint16_t type, const void *body, size_t size) {
    std::vector<uint8_t> msg(sizeof(ft_head) + size);
    ft_head h{type, 0, uint32_t(size)};
    std::memcpy(msg.data(), &h, sizeof h);
    std::memcpy(msg.data() + sizeof h, body, size);
    out_.push_back(std::move(msg));
}

std::vector<std::vector<uint8_t>> App::Out() { return std::move(out_); }

std::string App::Take(uint16_t type, const void *body, size_t size, int fd) {
    // fd is closed on every path: by Mapped, or here
    auto refuse = [&](const std::string &why) {
        if (fd >= 0) close(fd);
        return why;
    };
    auto sized = [&](size_t want) { return size == want; };
    if (!greeted_ && type != FT_HELLO) return refuse("the first message must be HELLO");
    switch (type) {
        case FT_HELLO: {
            if (greeted_ || !sized(sizeof(ft_hello))) return refuse("a bad HELLO");
            ft_hello h;
            std::memcpy(&h, body, sizeof h);
            if (h.version != FT_PROTO_VERSION) return refuse("protocol version " + std::to_string(h.version) + ", the server speaks " + std::to_string(FT_PROTO_VERSION));
            name_ = Text(h.app, sizeof h.app);
            if (name_.empty()) name_ = "App";
            greeted_ = true;
            ft_ev_welcome w{FT_PROTO_VERSION};
            Send(FT_EV_WELCOME, &w, sizeof w);
            if (fd >= 0) close(fd);
            return "";
        }
        case FT_MESH: {
            if (!sized(sizeof(ft_mesh))) return refuse("a bad MESH");
            ft_mesh h;
            std::memcpy(&h, body, sizeof h);
            if (!h.id || meshes_.count(h.id)) return refuse("MESH " + std::to_string(h.id) + ": 0 or in use");
            if (meshes_.size() >= FT_MAX_MESHES) return refuse("too many meshes");
            if (!h.vertices || h.vertices > FT_MAX_MESH_VERTICES || !h.indices || h.indices % 3 || h.indices > 3 * FT_MAX_MESH_VERTICES || !h.parts ||
                h.parts > FT_MAX_MESH_PARTS)
                return refuse("MESH " + std::to_string(h.id) + ": counts out of range");
            const size_t want = size_t(h.vertices) * 8 * 4 + size_t(h.indices) * 4 + size_t(h.parts) * sizeof(ft_part);
            if (bytes_ + want > FT_MAX_BYTES) return refuse("meshes and textures past " + std::to_string(FT_MAX_BYTES >> 20) + " MB");
            Mapped map(fd, want);
            if (!map.data()) return "MESH " + std::to_string(h.id) + ": no memfd of " + std::to_string(want) + " bytes with it";
            MeshData d;
            const float *f = reinterpret_cast<const float *>(map.data());
            d.pos.assign(f, f + 3 * h.vertices), f += 3 * h.vertices;
            d.nrm.assign(f, f + 3 * h.vertices), f += 3 * h.vertices;
            d.uv.assign(f, f + 2 * h.vertices), f += 2 * h.vertices;
            const uint32_t *ix = reinterpret_cast<const uint32_t *>(f);
            d.idx.assign(ix, ix + h.indices);
            d.parts.resize(h.parts);
            std::memcpy(d.parts.data(), ix + h.indices, h.parts * sizeof(ft_part));
            if (!FiniteAll(d.pos.data(), int(d.pos.size()))) return "MESH " + std::to_string(h.id) + ": a position isn't a number, or is past 1e6";
            for (float &v : d.nrm)
                if (!std::isfinite(v)) v = 0;
            for (float &v : d.uv)
                if (!std::isfinite(v)) v = 0;
            for (uint32_t i : d.idx)
                if (i >= h.vertices) return "MESH " + std::to_string(h.id) + ": an index past its vertices";
            for (const ft_part &p : d.parts)
                if (p.count % 3 || p.first % 3 || p.first > h.indices || p.count > h.indices - p.first || p.slot >= FT_MAX_MODEL_MATERIALS)
                    return "MESH " + std::to_string(h.id) + ": a part outside its indices";
            for (int k = 0; k < 3; ++k) d.lo[k] = 1e30f, d.hi[k] = -1e30f;
            for (uint32_t v = 0; v < h.vertices; ++v)
                for (int k = 0; k < 3; ++k) d.lo[k] = std::min(d.lo[k], d.pos[v * 3 + k]), d.hi[k] = std::max(d.hi[k], d.pos[v * 3 + k]);
            Mesh m;
            m.handle = world_.gpu_.Mesh(d);
            if (!m.handle) return "MESH " + std::to_string(h.id) + ": the GPU can't take it";
            m.parts = d.parts, m.bytes = want;
            std::memcpy(m.lo, d.lo, sizeof m.lo), std::memcpy(m.hi, d.hi, sizeof m.hi);
            bytes_ += want;
            meshes_[h.id] = std::move(m);
            return "";
        }
        case FT_TEXTURE: {
            if (!sized(sizeof(ft_texture))) return refuse("a bad TEXTURE");
            ft_texture h;
            std::memcpy(&h, body, sizeof h);
            if (!h.id || textures_.count(h.id)) return refuse("TEXTURE " + std::to_string(h.id) + ": 0 or in use");
            if (textures_.size() >= FT_MAX_TEXTURES) return refuse("too many textures");
            if (!h.width || !h.height || h.width > FT_MAX_TEXTURE_SIDE || h.height > FT_MAX_TEXTURE_SIDE || (h.format != FT_RGBA8_SRGB && h.format != FT_RGBA8_LINEAR))
                return refuse("TEXTURE " + std::to_string(h.id) + ": a size or format out of range");
            const size_t want = size_t(h.width) * h.height * 4;
            if (bytes_ + want > FT_MAX_BYTES) return refuse("meshes and textures past " + std::to_string(FT_MAX_BYTES >> 20) + " MB");
            Mapped map(fd, want);
            if (!map.data()) return "TEXTURE " + std::to_string(h.id) + ": no memfd of " + std::to_string(want) + " bytes with it";
            TextureData t;
            t.width = int(h.width), t.height = int(h.height), t.srgb = h.format == FT_RGBA8_SRGB;
            t.rgba.assign(map.data(), map.data() + want);
            Tex x;
            x.handle = world_.gpu_.Texture(t);
            if (!x.handle) return "TEXTURE " + std::to_string(h.id) + ": the GPU can't take it";
            x.bytes = want;
            bytes_ += want;
            textures_[h.id] = x;
            return "";
        }
        case FT_MATERIAL: {
            if (!sized(sizeof(ft_material))) return refuse("a bad MATERIAL");
            Material m;
            std::memcpy(&m.m, body, sizeof m.m);
            if (!m.m.id || materials_.count(m.m.id)) return refuse("MATERIAL " + std::to_string(m.m.id) + ": 0 or in use");
            if (materials_.size() >= FT_MAX_MATERIALS) return refuse("too many materials");
            if (m.m.flags & ~uint32_t(FT_MAT_KNOWN)) return refuse("MATERIAL: unknown flags");
            float *nums[] = {m.m.base, m.m.emissive, &m.m.metallic, &m.m.roughness, &m.m.cutoff, &m.m.normal_scale};
            const int counts[] = {4, 3, 1, 1, 1, 1};
            for (int i = 0; i < 6; ++i)
                if (!FiniteAll(nums[i], counts[i])) return refuse("MATERIAL: a value isn't a number");
            materials_[m.m.id] = m;
            if (fd >= 0) close(fd);
            return "";
        }
        case FT_SCENE: case FT_SCENE_GONE: case FT_SCENE_SIZE: case FT_FREE: case FT_ENTITY: case FT_ENTITY_GONE:
        case FT_TRANSFORM: case FT_MODEL: case FT_INPUT: case FT_ENABLED: case FT_OPACITY: {
            if (fd >= 0) close(fd);
            static const std::map<uint16_t, size_t> kSize = {
                {FT_SCENE, sizeof(ft_scene)},       {FT_SCENE_GONE, sizeof(ft_id)},       {FT_SCENE_SIZE, sizeof(ft_scene_size)},
                {FT_FREE, sizeof(ft_free)},         {FT_ENTITY, sizeof(ft_entity)},       {FT_ENTITY_GONE, sizeof(ft_id)},
                {FT_TRANSFORM, sizeof(ft_transform)}, {FT_MODEL, sizeof(ft_model)},       {FT_INPUT, sizeof(ft_input)},
                {FT_ENABLED, sizeof(ft_enabled)},   {FT_OPACITY, sizeof(ft_opacity)}};
            if (!sized(kSize.at(type))) return "message " + std::to_string(type) + " is the wrong size";
            if (pending_.size() >= kMaxPending) return "too many changes without a COMMIT";
            Pending p{type, std::vector<uint8_t>(static_cast<const uint8_t *>(body), static_cast<const uint8_t *>(body) + size)};
            pending_.push_back(std::move(p));
            return "";
        }
        case FT_COMMIT:
            if (fd >= 0) close(fd);
            return Commit();
        default:
            return refuse("unknown message " + std::to_string(type));
    }
}

std::string App::Commit() {
    std::vector<Pending> todo = std::move(pending_);
    pending_.clear();
    for (const Pending &p : todo) {
        std::string why = Apply(p);
        if (!why.empty()) return why;
    }
    ++world_.version_;
    return "";
}

int App::Depth(uint32_t entity) const {
    int n = 0;
    for (uint32_t at = entity; at; ++n) at = entities_.at(at).parent;
    return n;
}

int App::Height(uint32_t entity) const {
    int h = 0;
    for (uint32_t c : entities_.at(entity).children) h = std::max(h, Height(c));
    return h + 1;
}

bool App::Under(uint32_t entity, uint32_t ancestor) const {
    for (uint32_t at = entity; at;) {
        if (at == ancestor) return true;
        auto it = entities_.find(at);
        at = it == entities_.end() ? 0 : it->second.parent;
    }
    return false;
}

void App::Drop(Entity &e) {
    for (uint32_t c : std::vector<uint32_t>(e.children)) Drop(entities_.at(c));
    std::vector<uint32_t> *list = nullptr;
    if (e.parent) list = &entities_.at(e.parent).children;
    else if (scenes_.count(e.scene)) list = &scenes_.at(e.scene).roots;
    if (list) list->erase(std::remove(list->begin(), list->end(), e.id), list->end());
    if (world_.hoverApp_ == id_ && world_.hoverEntity_ == e.id) world_.hoverApp_ = 0, world_.hoverEntity_ = 0;
    entities_.erase(e.id);
}

std::string App::Apply(const Pending &p) {
    const void *b = p.body.data();
    switch (p.type) {
        case FT_SCENE: {
            ft_scene s;
            std::memcpy(&s, b, sizeof s);
            if (!s.id || scenes_.count(s.id)) return "SCENE " + std::to_string(s.id) + ": 0 or in use";
            if (scenes_.size() >= FT_MAX_SCENES) return "too many scenes";
            if ((s.kind != FT_WINDOW && s.kind != FT_VOLUME) || !FiniteAll(s.size, 3)) return "SCENE: a bad kind or size";
            Scene sc;
            sc.id = s.id, sc.kind = s.kind, sc.title = Text(s.title, sizeof s.title);
            for (int k = 0; k < 3; ++k) {
                sc.size[k] = std::min(std::max(s.size[k], k == 2 && s.kind == FT_WINDOW ? 0.f : 0.05f), 5.f);
                sc.lo[k] = -sc.size[k] / 2, sc.hi[k] = sc.size[k] / 2;
            }
            sc.pose = world_.PlaceNew(sc.kind, sc.size);
            sc.placed = true;
            ft_ev_placed pl{};
            pl.scene = sc.id;
            std::memcpy(pl.pose, sc.pose.m, sizeof pl.pose);
            std::memcpy(pl.size, sc.size, sizeof pl.size);
            Send(FT_EV_PLACED, &pl, sizeof pl);
            scenes_[s.id] = std::move(sc);
            closed_.erase(s.id);
            return "";
        }
        case FT_SCENE_SIZE: {
            ft_scene_size s;
            std::memcpy(&s, b, sizeof s);
            auto it = scenes_.find(s.id);
            if (it == scenes_.end() && closed_.count(s.id)) return "";
            if (it == scenes_.end() || !FiniteAll(s.size, 3)) return "SCENE_SIZE: no such scene, or a bad size";
            Scene &sc = it->second;
            for (int k = 0; k < 3; ++k) {
                sc.size[k] = std::min(std::max(s.size[k], k == 2 && sc.kind == FT_WINDOW ? 0.f : 0.05f), 5.f);
                sc.lo[k] = -sc.size[k] / 2, sc.hi[k] = sc.size[k] / 2;
            }
            return "";
        }
        case FT_SCENE_GONE: {
            ft_id s;
            std::memcpy(&s, b, sizeof s);
            closed_.erase(s.id);
            auto it = scenes_.find(s.id);
            if (it == scenes_.end()) return "";   // the viewer may have closed it already
            for (uint32_t r : std::vector<uint32_t>(it->second.roots)) Drop(entities_.at(r));
            scenes_.erase(it);
            return "";
        }
        case FT_FREE: {
            ft_free f;
            std::memcpy(&f, b, sizeof f);
            if (f.kind == FT_FREE_MESH) {
                auto it = meshes_.find(f.id);
                if (it == meshes_.end()) return "FREE: no mesh " + std::to_string(f.id);
                world_.gpu_.FreeMesh(it->second.handle), bytes_ -= it->second.bytes, meshes_.erase(it);
            } else if (f.kind == FT_FREE_TEXTURE) {
                auto it = textures_.find(f.id);
                if (it == textures_.end()) return "FREE: no texture " + std::to_string(f.id);
                world_.gpu_.FreeTexture(it->second.handle), bytes_ -= it->second.bytes, textures_.erase(it);
            } else if (f.kind == FT_FREE_MATERIAL) {
                if (!materials_.erase(f.id)) return "FREE: no material " + std::to_string(f.id);
            } else {
                return "FREE: an unknown kind";
            }
            return "";
        }
        case FT_ENTITY: {
            ft_entity e;
            std::memcpy(&e, b, sizeof e);
            if (e.id && closed_.count(e.scene)) {   // into a scene the viewer closed: gone with it
                if (entities_.count(e.id)) Drop(entities_.at(e.id));
                gone_.insert(e.id);
                return "";
            }
            if (!e.id || !scenes_.count(e.scene)) return "ENTITY " + std::to_string(e.id) + ": 0, or no scene " + std::to_string(e.scene);
            if (e.parent && (!entities_.count(e.parent) || entities_.at(e.parent).scene != e.scene))
                return "ENTITY " + std::to_string(e.id) + ": no parent " + std::to_string(e.parent) + " in that scene";
            auto it = entities_.find(e.id);
            if (e.parent && Depth(e.parent) + (it == entities_.end() ? 1 : Height(e.id)) > kMaxDepth)
                return "ENTITY " + std::to_string(e.id) + ": more than " + std::to_string(kMaxDepth) + " deep";
            if (it == entities_.end()) {
                if (entities_.size() >= FT_MAX_ENTITIES) return "too many entities";
                Entity n;
                n.id = e.id, n.scene = e.scene, n.parent = e.parent, n.name = Text(e.name, sizeof e.name);
                entities_[e.id] = std::move(n);
            } else {   // moved to another parent, or another scene
                if (e.parent && Under(e.parent, e.id)) return "ENTITY " + std::to_string(e.id) + ": under itself";
                Entity &n = it->second;
                auto &from = n.parent ? entities_.at(n.parent).children : scenes_.at(n.scene).roots;
                from.erase(std::remove(from.begin(), from.end(), n.id), from.end());
                n.parent = e.parent;
                n.name = Text(e.name, sizeof e.name);
                // the whole subtree goes with it
                std::vector<uint32_t> stack{n.id};
                while (!stack.empty()) {
                    Entity &c = entities_.at(stack.back());
                    stack.pop_back();
                    c.scene = e.scene;
                    stack.insert(stack.end(), c.children.begin(), c.children.end());
                }
            }
            (e.parent ? entities_.at(e.parent).children : scenes_.at(e.scene).roots).push_back(e.id);
            gone_.erase(e.id);
            return "";
        }
        case FT_ENTITY_GONE: {
            ft_id e;
            std::memcpy(&e, b, sizeof e);
            auto it = entities_.find(e.id);
            if (it != entities_.end()) Drop(it->second);   // gone already with its scene: fine
            gone_.erase(e.id);
            return "";
        }
        case FT_TRANSFORM: {
            ft_transform t;
            std::memcpy(&t, b, sizeof t);
            auto it = entities_.find(t.id);
            if (it == entities_.end() && Late(t.id)) return "";
            if (it == entities_.end()) return "TRANSFORM: no entity " + std::to_string(t.id);
            M m;
            std::memcpy(m.m, t.m, sizeof m.m);
            if (!math34::Finite(m)) return "TRANSFORM: a value isn't a number, or is past 1e6";
            it->second.local = m;
            return "";
        }
        case FT_MODEL: {
            ft_model m;
            std::memcpy(&m, b, sizeof m);
            auto it = entities_.find(m.id);
            if (it == entities_.end() && Late(m.id)) return "";
            if (it == entities_.end()) return "MODEL: no entity " + std::to_string(m.id);
            if (m.count > FT_MAX_MODEL_MATERIALS) return "MODEL: too many materials";
            it->second.mesh = m.mesh;
            it->second.mats.assign(m.materials, m.materials + m.count);
            return "";
        }
        case FT_INPUT: {
            ft_input in;
            std::memcpy(&in, b, sizeof in);
            auto it = entities_.find(in.id);
            if (it == entities_.end() && Late(in.id)) return "";
            if (it == entities_.end()) return "INPUT: no entity " + std::to_string(in.id);
            if ((in.flags & ~uint32_t(FT_IN_KNOWN)) || !FiniteAll(in.centre, 3) || !FiniteAll(in.half, 3)) return "INPUT: unknown flags or a bad box";
            it->second.input = in.flags;
            for (int k = 0; k < 3; ++k) it->second.centre[k] = in.centre[k], it->second.half[k] = std::fabs(in.half[k]);
            return "";
        }
        case FT_ENABLED: {
            ft_enabled en;
            std::memcpy(&en, b, sizeof en);
            auto it = entities_.find(en.id);
            if (it == entities_.end() && Late(en.id)) return "";
            if (it == entities_.end()) return "ENABLED: no entity " + std::to_string(en.id);
            it->second.enabled = en.on != 0;
            return "";
        }
        case FT_OPACITY: {
            ft_opacity o;
            std::memcpy(&o, b, sizeof o);
            auto it = entities_.find(o.id);
            if (it == entities_.end() && Late(o.id)) return "";
            if (it == entities_.end() || !std::isfinite(o.opacity)) return "OPACITY: no entity " + std::to_string(o.id);
            it->second.opacity = std::min(std::max(o.opacity, 0.f), 1.f);
            return "";
        }
    }
    return "unknown message";
}

void App::FreeAll() {
    for (auto &m : meshes_) world_.gpu_.FreeMesh(m.second.handle);
    for (auto &t : textures_) world_.gpu_.FreeTexture(t.second.handle);
    meshes_.clear(), textures_.clear(), materials_.clear(), entities_.clear(), scenes_.clear(), closed_.clear(), gone_.clear();
    bytes_ = 0;
}

// ---- World ----

World::~World() {
    for (auto &a : apps_) a->FreeAll();
}

void World::Clear() {
    for (auto &a : apps_) a->FreeAll();
    ++version_;
}

App &World::Join() {
    apps_.push_back(std::unique_ptr<App>(new App(*this, next_++)));
    return *apps_.back();
}

void World::Leave(App &app) {
    if (hoverApp_ == app.id_) hoverApp_ = 0, hoverEntity_ = 0;
    app.FreeAll();
    apps_.erase(std::find_if(apps_.begin(), apps_.end(), [&](const auto &p) { return p.get() == &app; }));
    ++version_;
}

App *World::Find(uint64_t id) {
    for (auto &a : apps_)
        if (a->id_ == id) return a.get();
    return nullptr;
}

M World::PlaceNew(uint32_t kind, const float size[3]) {
    if (placer_) return placer_(placerCtx_, kind, size, Scenes());
    return math34::YawAt(0, 1, 0, 1.4, -1.2);
}

bool World::Make(App &owner, uint32_t scene, const std::string &title, const MeshData &mesh, const std::vector<ft_material> &mats,
                 const std::vector<TextureData> &textures, std::string &why) {
    if (owner.scenes_.count(scene)) return why = "a scene with that id already", false;
    App::Scene sc;
    sc.id = scene, sc.kind = FT_VOLUME, sc.title = title;
    for (int k = 0; k < 3; ++k) sc.lo[k] = mesh.lo[k], sc.hi[k] = mesh.hi[k], sc.size[k] = mesh.hi[k] - mesh.lo[k];
    sc.placed = true;
    // its textures, materials and mesh under ids of its own: the scene's id times 1000 and up
    const uint32_t base = scene * 1000;
    std::vector<uint32_t> tex(textures.size());
    for (size_t i = 0; i < textures.size(); ++i) {
        App::Tex t;
        t.handle = gpu_.Texture(textures[i]);
        t.bytes = textures[i].rgba.size();
        owner.bytes_ += t.bytes;
        tex[i] = base + 1 + uint32_t(i);
        owner.textures_[tex[i]] = t;
    }
    std::vector<uint32_t> matIds;
    for (size_t i = 0; i < mats.size(); ++i) {
        Material m;
        m.m = mats[i];
        auto remap = [&](uint32_t &t) { t = t && t <= tex.size() ? tex[t - 1] : 0; };   // the material's textures are 1-based into `textures`
        remap(m.m.base_tex), remap(m.m.emissive_tex), remap(m.m.normal_tex), remap(m.m.mr_tex);
        m.m.id = base + 500 + uint32_t(i);
        owner.materials_[m.m.id] = m;
        matIds.push_back(m.m.id);
    }
    App::Mesh me;
    me.handle = gpu_.Mesh(mesh);
    if (!me.handle) return why = "the GPU can't take its mesh", false;
    me.parts = mesh.parts, me.bytes = mesh.pos.size() * 4 * 8 / 3 + mesh.idx.size() * 4;
    std::memcpy(me.lo, mesh.lo, sizeof me.lo), std::memcpy(me.hi, mesh.hi, sizeof me.hi);
    owner.bytes_ += me.bytes;
    owner.meshes_[base + 999] = me;
    App::Entity e;
    e.id = base + 999, e.scene = scene, e.name = title, e.mesh = base + 999, e.mats = matIds;
    e.input = FT_IN_COLLISION;
    owner.entities_[e.id] = e;
    sc.roots.push_back(e.id);
    sc.pose = PlaceNew(FT_VOLUME, sc.size);
    owner.scenes_[scene] = std::move(sc);
    ++version_;
    return true;
}

bool World::Move(uint64_t app, uint32_t scene, const M &pose) {
    App *a = Find(app);
    if (!a || !a->scenes_.count(scene) || !math34::Finite(pose)) return false;
    a->scenes_[scene].pose = pose;
    ft_ev_placed pl{};
    pl.scene = scene;
    std::memcpy(pl.pose, pose.m, sizeof pl.pose);
    std::memcpy(pl.size, a->scenes_[scene].size, sizeof pl.size);
    a->Send(FT_EV_PLACED, &pl, sizeof pl);
    ++version_;
    return true;
}

bool World::Close(uint64_t app, uint32_t scene) {
    App *a = Find(app);
    if (!a || !a->scenes_.count(scene)) return false;
    std::vector<uint32_t> stack(a->scenes_[scene].roots);
    while (!stack.empty()) {
        const App::Entity &e = a->entities_.at(stack.back());
        stack.pop_back();
        a->gone_.insert(e.id);
        stack.insert(stack.end(), e.children.begin(), e.children.end());
    }
    for (uint32_t r : std::vector<uint32_t>(a->scenes_[scene].roots)) a->Drop(a->entities_.at(r));
    a->scenes_.erase(scene);
    a->closed_.insert(scene);
    ft_id c{scene};
    a->Send(FT_EV_CLOSED, &c, sizeof c);
    ++version_;
    return true;
}

void World::Hover(uint64_t app, uint32_t entity) {
    if (app == hoverApp_ && entity == hoverEntity_) return;
    hoverApp_ = app, hoverEntity_ = entity;
    ++version_;
}

void Draw::InScene(const M &pose) {
    origin[0] = pose.m[3], origin[1] = pose.m[7], origin[2] = pose.m[11];
    const float z[3] = {pose.m[2], pose.m[6], pose.m[10]}, len = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    for (int k = 0; k < 3; ++k) facing[k] = len > 1e-9f ? z[k] / len : 0;
}

void World::Event(uint64_t app, const ft_ev_event &ev) {
    if (App *a = Find(app)) a->Send(FT_EV_EVENT, &ev, sizeof ev);
}

void World::Walk(const App &a, const App::Scene &s, uint32_t id, const M &parent, float opacity, bool input, std::vector<Draw> *draws,
                 std::vector<Target> *targets) const {
    const App::Entity &e = a.entities_.at(id);
    if (!e.enabled) return;
    const M w = math34::Mul(parent, e.local);
    opacity *= e.opacity;
    input = input || (e.input & FT_IN_TARGET);
    const App::Mesh *mesh = nullptr;
    if (e.mesh) {
        auto it = a.meshes_.find(e.mesh);
        if (it != a.meshes_.end()) mesh = &it->second;
    }
    const bool hovered = hoverApp_ == a.id_ && hoverEntity_ == e.id && (e.input & FT_IN_HOVER);
    if (draws && mesh && opacity > 0.001f) {
        Draw d;
        d.world = w, d.mesh = mesh->handle, d.parts = mesh->parts, d.opacity = opacity, d.hover = hovered;
        d.InScene(s.pose);
        std::memcpy(d.lo, mesh->lo, sizeof d.lo), std::memcpy(d.hi, mesh->hi, sizeof d.hi);
        for (const ft_part &p : mesh->parts) {
            Material m;
            m.m.base[0] = m.m.base[1] = m.m.base[2] = m.m.base[3] = 1, m.m.roughness = 0.6f, m.m.cutoff = 0.5f, m.m.normal_scale = 1;
            if (p.slot < e.mats.size()) {
                auto it = a.materials_.find(e.mats[p.slot]);
                if (it != a.materials_.end()) {
                    m = it->second;
                    auto tex = [&](uint32_t id) {
                        auto t = a.textures_.find(id);
                        return t == a.textures_.end() ? 0u : t->second.handle;
                    };
                    m.base = tex(m.m.base_tex), m.emissive = tex(m.m.emissive_tex), m.normal = tex(m.m.normal_tex), m.mr = tex(m.m.mr_tex);
                }
            }
            d.mats.push_back(m);
        }
        draws->push_back(std::move(d));
    }
    if (targets && (e.input & FT_IN_COLLISION)) {
        Target t;
        t.world = w, t.app = a.id_, t.scene = s.id, t.entity = e.id, t.input = input, t.hover = (e.input & FT_IN_HOVER) != 0;
        const bool given = e.half[0] > 0 || e.half[1] > 0 || e.half[2] > 0;
        for (int k = 0; k < 3; ++k) {
            if (given) t.centre[k] = e.centre[k], t.half[k] = e.half[k];
            else if (mesh) t.centre[k] = (mesh->lo[k] + mesh->hi[k]) / 2, t.half[k] = (mesh->hi[k] - mesh->lo[k]) / 2;
            else t.centre[k] = 0, t.half[k] = 0;
        }
        if (t.half[0] > 0 || t.half[1] > 0 || t.half[2] > 0) targets->push_back(t);
    }
    for (uint32_t c : e.children) Walk(a, s, c, w, opacity, input, draws, targets);
}

std::vector<Draw> World::Draws() const {
    std::vector<Draw> out;
    for (const auto &a : apps_)
        for (const auto &s : a->scenes_)
            for (uint32_t r : s.second.roots) Walk(*a, s.second, r, s.second.pose, 1, false, &out, nullptr);
    return out;
}

std::vector<Target> World::Targets() const {
    std::vector<Target> out;
    for (const auto &a : apps_)
        for (const auto &s : a->scenes_)
            for (uint32_t r : s.second.roots) Walk(*a, s.second, r, s.second.pose, 1, false, nullptr, &out);
    return out;
}

std::vector<Placed> World::Scenes() const {
    std::vector<Placed> out;
    for (const auto &a : apps_)
        for (const auto &s : a->scenes_) {
            Placed p;
            p.app = a->id_, p.scene = s.first, p.kind = s.second.kind, p.pose = s.second.pose, p.title = s.second.title;
            std::memcpy(p.lo, s.second.lo, sizeof p.lo), std::memcpy(p.hi, s.second.hi, sizeof p.hi);
            out.push_back(p);
        }
    return out;
}

}  // namespace world
