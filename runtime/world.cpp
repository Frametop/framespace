// framespace's world (world.h): apps joining and leaving, their scenes placed, moved and closed,
// and what's drawn and hit, walked from each app's scenes. intake.cpp has each app's own side.
#include "world.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace world {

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
    // its mesh first: when the GPU can't take it, nothing else has been made
    App::Mesh me;
    me.handle = gpu_.Mesh(mesh);
    if (!me.handle) return why = "the GPU can't take its mesh", false;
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
        a->gone_[e.id] = scene;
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

void Draw::Clip(const M &pose, uint32_t kind, const float lo[3], const float hi[3]) {
    if (!math34::Inverse(pose, sceneInverse)) return;
    Bounds(kind, lo, hi, clipLo, clipHi);
}

void Draw::InScene(const M &pose) {
    origin[0] = pose.m[3], origin[1] = pose.m[7], origin[2] = pose.m[11];
    const float z[3] = {pose.m[2], pose.m[6], pose.m[10]}, len = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    for (int k = 0; k < 3; ++k) facing[k] = len > 1e-9f ? z[k] / len : 0;
}

bool World::DragPoses(uint64_t app, uint32_t scene) {
    auto *a = Find(app);
    if (!a || !a->dragPoses_) return false;
    auto it = a->scenes_.find(scene);
    return it != a->scenes_.end() && it->second.kind == FT_IMMERSIVE;
}

void World::Event(uint64_t app, const ft_ev_event &ev) {
    if (App *a = Find(app)) {
        const bool pose = ev.source == FT_SRC_CONTROLLER && ev.kind != FT_TAP && DragPoses(app, ev.scene);
        a->Send(FT_EV_EVENT, &ev, pose ? sizeof ev : offsetof(ft_ev_event, device));
    }
}

std::vector<World::Watcher> World::Watchers() const {
    std::vector<Watcher> out;
    for (const auto &a : apps_) {
        if (!a->tracks_) continue;
        for (const auto &s : a->scenes_)
            if (s.second.kind == FT_IMMERSIVE) out.push_back({a->id_, s.first, a->tracks_, s.second.pose});
    }
    return out;
}

void App::Activity(bool active) {
    if (!watchesActivity_) return;
    const ft_ev_activity event{active ? 1u : 0u};
    Send(FT_EV_ACTIVITY, &event, sizeof event);
}

void World::SetActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    for (auto &app : apps_) app->Activity(active);
}

void World::Tracked(uint64_t app, const ft_ev_tracked &ev) {
    App *a = Find(app);
    if (a && a->out_.empty()) a->Send(FT_EV_TRACKED, &ev, sizeof ev);
}

void World::Walk(const App &a, const App::Scene &s, uint32_t id, const M &parent, float opacity, bool input, uint32_t lights, std::vector<Draw> *draws,
                 std::vector<Target> *targets) const {
    const App::Entity &e = a.entities_.at(id);
    if (!e.enabled) return;
    const M w = math34::Mul(parent, e.local);
    // each transform is in range, but enough of them scaled up one under another aren't: what
    // went past a float isn't drawn or hit, nor is anything under it
    if (!math34::Finite(w)) return;
    opacity *= e.opacity;
    input = input || (e.input & FT_IN_TARGET);
    if (e.input & FT_IN_HOVER) lights = e.id;
    const App::Mesh *mesh = nullptr;
    if (e.mesh) {
        auto it = a.meshes_.find(e.mesh);
        if (it != a.meshes_.end()) mesh = &it->second;
    }
    if (draws && mesh && opacity > 0.001f) {
        Draw d;
        d.world = w, d.mesh = mesh->handle, d.parts = mesh->parts, d.opacity = opacity;
        d.app = a.id_, d.scene = s.id, d.lights = lights;
        d.InScene(s.pose);
        d.Clip(s.pose, s.kind, s.lo, s.hi);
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
        t.world = w, t.app = a.id_, t.scene = s.id, t.entity = e.id, t.input = input, t.lights = lights;
        t.scenePose = s.pose;
        Bounds(s.kind, s.lo, s.hi, t.clipLo, t.clipHi);
        const bool given = e.half[0] > 0 || e.half[1] > 0 || e.half[2] > 0;
        for (int k = 0; k < 3; ++k) {
            if (given) t.centre[k] = e.centre[k], t.half[k] = e.half[k];
            else if (mesh) t.centre[k] = (mesh->lo[k] + mesh->hi[k]) / 2, t.half[k] = (mesh->hi[k] - mesh->lo[k]) / 2;
            else t.centre[k] = 0, t.half[k] = 0;
        }
        t.shape = e.input & (FT_IN_ROUND | FT_IN_CAPSULE | FT_IN_MESH);
        if (t.shape & FT_IN_MESH) t.mesh = mesh ? mesh->hit : nullptr, t.shape = t.mesh ? FT_IN_MESH : 0;
        if (t.half[0] > 0 || t.half[1] > 0 || t.half[2] > 0) targets->push_back(t);
    }
    for (uint32_t c : e.children) Walk(a, s, c, w, opacity, input, lights, draws, targets);
}

std::vector<Draw> World::Draws() const {
    std::vector<Draw> out;
    for (const auto &a : apps_)
        for (const auto &s : a->scenes_)
            for (uint32_t r : s.second.roots) Walk(*a, s.second, r, s.second.pose, 1, false, 0, &out, nullptr);
    return out;
}

std::vector<Target> World::Targets() const {
    std::vector<Target> out;
    for (const auto &a : apps_)
        for (const auto &s : a->scenes_)
            for (uint32_t r : s.second.roots) Walk(*a, s.second, r, s.second.pose, 1, false, 0, nullptr, &out);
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
