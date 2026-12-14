// What an app sends framespace (world.h): its messages checked, held until its COMMIT and applied
// there to its scene graph, and what it is sent back. world.cpp has the world they all share.
#include "world.h"

#include "uploads.h"
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace world {

namespace {

// Messages waiting for a commit: enough for every entity an app may have, each with what the
// SDK sends a new one (ENTITY, TRANSFORM, MODEL, INPUT, ENABLED, OPACITY) and room over.
constexpr size_t kMaxPending = size_t(FT_MAX_ENTITIES) * 8;
constexpr int kMaxDepth = 128;            // entities under entities: the walks over them recurse

// A name from an app, as one line of plain text: it goes in framespace's replies and logs, a line each.
std::string Text(const char *s, size_t cap) {
    std::string t(s, strnlen(s, cap));
    for (char &c : t)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
    return t;
}

bool FiniteAll(const float *v, int n) {
    for (int i = 0; i < n; ++i)
        if (!std::isfinite(v[i]) || std::fabs(v[i]) > 1e6f) return false;
    return true;
}

}  // namespace

void App::Send(uint16_t type, const void *body, size_t size) {
    std::vector<uint8_t> msg(sizeof(ft_head) + size);
    ft_head h{type, 0, uint32_t(size)};
    if (type == FT_EV_WELCOME) h.pad = FT_CAP_TEXT | FT_CAP_ACTIVITY | FT_CAP_DRAG_POSES | FT_CAP_HANDS_STOP;
    std::memcpy(msg.data(), &h, sizeof h);
    std::memcpy(msg.data() + sizeof h, body, size);
    out_.push_back(std::move(msg));
}

std::deque<std::vector<uint8_t>> &App::Out() { return out_; }

std::string App::Take(uint16_t type, const void *body, size_t size, int fd, Upload *upload) {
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
            if (!map.data()) return "MESH " + std::to_string(h.id) + ": no sealed memfd of " + std::to_string(want) + " bytes with it";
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
            if (d.idx.size() <= kMostHitIndices) m.hit = std::make_shared<HitMesh>(HitMesh{std::move(d.pos), std::move(d.idx)});
            std::memcpy(m.lo, d.lo, sizeof m.lo), std::memcpy(m.hi, d.hi, sizeof m.hi);
            bytes_ += want;
            meshes_[h.id] = std::move(m);
            return "";
        }
        case FT_TEXTURE: {
            if (!sized(sizeof(ft_texture))) return refuse("a bad TEXTURE");
            ft_texture h;
            std::memcpy(&h, body, sizeof h);
            if (!h.id || textures_.count(h.id) || incomingTextures_.count(h.id)) return refuse("TEXTURE " + std::to_string(h.id) + ": 0 or in use");
            if (textures_.size() + incomingTextures_.size() >= FT_MAX_TEXTURES) return refuse("too many textures");
            if (!h.width || !h.height || h.width > FT_MAX_TEXTURE_SIDE || h.height > FT_MAX_TEXTURE_SIDE || (h.format != FT_RGBA8_SRGB && h.format != FT_RGBA8_LINEAR))
                return refuse("TEXTURE " + std::to_string(h.id) + ": a size or format out of range");
            const size_t want = size_t(h.width) * h.height * 4;
            if (bytes_ + want > FT_MAX_BYTES) return refuse("meshes and textures past " + std::to_string(FT_MAX_BYTES >> 20) + " MB");
            auto map = std::make_unique<Mapped>(fd, want);
            if (!map->data()) return "TEXTURE " + std::to_string(h.id) + ": no sealed memfd of " + std::to_string(want) + " bytes with it";
            Tex x;
            auto *stream = world_.gpu_.Stream();
            if (upload && stream && want >= UploadBudget::kSlice) {
                x.handle = upload->Start(*stream, h, std::move(map));
            } else {
                TextureData t;
                t.width = int(h.width), t.height = int(h.height), t.srgb = h.format == FT_RGBA8_SRGB;
                t.rgba.assign(map->data(), map->data() + want);
                x.handle = world_.gpu_.Texture(t);
            }
            if (!x.handle) return "TEXTURE " + std::to_string(h.id) + ": the GPU can't take it";
            x.bytes = want;
            bytes_ += want;
            incomingTextures_[h.id] = x;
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
        case FT_DRAG_POSES:
            if (size || fd >= 0) return refuse("a bad DRAG_POSES");
            dragPoses_ = true;
            return "";
        case FT_HANDS_STOP: {
            ft_hands_stop h;
            if (size != sizeof h || fd >= 0) return refuse("a bad HANDS_STOP");
            std::memcpy(&h, body, sizeof h);
            if (h.on > 1) return refuse("a bad HANDS_STOP");
            if (handsStop_ != (h.on == 1)) handsStop_ = h.on == 1, ++world_.version_;   // its draws say so (Draw::handsStop)
            return "";
        }
        case FT_WATCH_ACTIVITY:
            if (size || fd >= 0) return refuse("a bad WATCH_ACTIVITY");
            if (!watchesActivity_) {
                watchesActivity_ = true;
                Activity(world_.active_);
            }
            return "";
        case FT_TRACK: {
            if (!sized(sizeof(ft_track))) return refuse("a bad TRACK");
            ft_track t;
            std::memcpy(&t, body, sizeof t);
            if (t.flags & ~uint32_t(FT_TRACK_KNOWN)) return refuse("TRACK: unknown flags");
            tracks_ = t.flags;
            if (fd >= 0) close(fd);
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
    // The listener serializes Commit with all draws. A failed commit
    // disconnects this app before the next draw. FREE may refer to a new ID.
    textures_.merge(incomingTextures_);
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

void App::Heard(uint32_t scene) {
    if (!closed_.erase(scene)) return;
    for (auto g = gone_.begin(); g != gone_.end();) g = g->second == scene ? gone_.erase(g) : std::next(g);
}

void App::Drop(Entity &e) {
    for (uint32_t c : std::vector<uint32_t>(e.children)) Drop(entities_.at(c));
    std::vector<uint32_t> *list = nullptr;
    if (e.parent) list = &entities_.at(e.parent).children;
    else if (scenes_.count(e.scene)) list = &scenes_.at(e.scene).roots;
    if (list) list->erase(std::remove(list->begin(), list->end(), e.id), list->end());
    entities_.erase(e.id);
}

// A scene's size, kept between what can be seen and what's sane, and its box.
void App::Resize(Scene &sc, const float size[3]) {
    const float most = sc.kind == FT_IMMERSIVE ? 20.f : 5.f;
    for (int k = 0; k < 3; ++k) {
        sc.size[k] = std::min(std::max(size[k], k == 2 && sc.kind == FT_WINDOW ? 0.f : 0.05f), most);
        sc.lo[k] = -sc.size[k] / 2, sc.hi[k] = sc.size[k] / 2;
    }
}

std::string App::Apply(const Pending &p) {
    const void *b = p.body.data();
    switch (p.type) {
        case FT_SCENE: {
            ft_scene s;
            std::memcpy(&s, b, sizeof s);
            if (!s.id || scenes_.count(s.id)) return "SCENE " + std::to_string(s.id) + ": 0 or in use";
            if (scenes_.size() >= FT_MAX_SCENES) return "too many scenes";
            if ((s.kind != FT_WINDOW && s.kind != FT_VOLUME && s.kind != FT_IMMERSIVE) || !FiniteAll(s.size, 3)) return "SCENE: a bad kind or size";
            Scene sc;
            sc.id = s.id, sc.kind = s.kind, sc.title = Text(s.title, sizeof s.title);
            Resize(sc, s.size);
            sc.pose = world_.PlaceNew(sc.kind, sc.size);
            sc.placed = true;
            ft_ev_placed pl{};
            pl.scene = sc.id;
            std::memcpy(pl.pose, sc.pose.m, sizeof pl.pose);
            std::memcpy(pl.size, sc.size, sizeof pl.size);
            Send(FT_EV_PLACED, &pl, sizeof pl);
            scenes_[s.id] = std::move(sc);
            Heard(s.id);   // a closed one's id made again: it has heard, as with SCENE_GONE
            return "";
        }
        case FT_SCENE_SIZE: {
            ft_scene_size s;
            std::memcpy(&s, b, sizeof s);
            auto it = scenes_.find(s.id);
            if (it == scenes_.end() && closed_.count(s.id)) return "";
            if (it == scenes_.end() || !FiniteAll(s.size, 3)) return "SCENE_SIZE: no such scene, or a bad size";
            Scene &sc = it->second;
            Resize(sc, s.size);
            return "";
        }
        case FT_SCENE_GONE: {
            ft_id s;
            std::memcpy(&s, b, sizeof s);
            Heard(s.id);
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
                if (entities_.count(e.id)) {   // with what's under it, each held until it's taken back
                    std::vector<uint32_t> stack{e.id};
                    while (!stack.empty()) {
                        const Entity &n = entities_.at(stack.back());
                        stack.pop_back();
                        gone_[n.id] = e.scene;
                        stack.insert(stack.end(), n.children.begin(), n.children.end());
                    }
                    Drop(entities_.at(e.id));
                }
                // an id it's yet to take back still counts: it holds its place until then
                else if (!gone_.count(e.id) && entities_.size() + gone_.size() >= FT_MAX_ENTITIES) return "too many entities";
                gone_[e.id] = e.scene;
                return "";
            }
            if (!e.id || !scenes_.count(e.scene)) return "ENTITY " + std::to_string(e.id) + ": 0, or no scene " + std::to_string(e.scene);
            if (e.parent && (!entities_.count(e.parent) || entities_.at(e.parent).scene != e.scene))
                return "ENTITY " + std::to_string(e.id) + ": no parent " + std::to_string(e.parent) + " in that scene";
            auto it = entities_.find(e.id);
            if (e.parent && Depth(e.parent) + (it == entities_.end() ? 1 : Height(e.id)) > kMaxDepth)
                return "ENTITY " + std::to_string(e.id) + ": more than " + std::to_string(kMaxDepth) + " deep";
            if (it == entities_.end()) {   // an id held for a closed scene, taken back here, keeps its place
                if (!gone_.count(e.id) && entities_.size() + gone_.size() >= FT_MAX_ENTITIES) return "too many entities";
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
    for (auto &t : incomingTextures_) world_.gpu_.FreeTexture(t.second.handle);
    incomingTextures_.clear();
    for (auto &t : textures_) world_.gpu_.FreeTexture(t.second.handle);
    meshes_.clear(), textures_.clear(), materials_.clear(), entities_.clear(), scenes_.clear(), closed_.clear(), gone_.clear();
    bytes_ = 0;
}

}  // namespace world
