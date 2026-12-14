// What framespace holds of its apps (DESIGN.md): each app's scenes, entities, meshes, textures and
// materials, taken from protocol messages (ftspace_proto.h), checked, and applied together on a
// commit. It works out what is to be drawn and what can be hit, in the room. No GPU, SteamVR or
// sockets here: meshes and textures go to the GPU through a Gpu the caller gives it, and the
// tests give it one that only counts.
#pragma once

#include "math34.h"
#include "../sdk/Sources/CFTSpace/include/ftspace_proto.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace world {

// What this server offers an app beyond the protocol (FT_CAP_*), told in its welcome, and by
// `framespace --protocol` to a launcher choosing a server (samples/runtime.sh).
constexpr uint16_t kCapabilities = FT_CAP_TEXT | FT_CAP_ACTIVITY | FT_CAP_DRAG_POSES | FT_CAP_HANDS_STOP;

using math34::M;

// A mesh's data as the protocol carries it, checked.
struct MeshData {
    std::vector<float> pos, nrm, uv;   // vertices x 3, x 3, x 2
    std::vector<uint32_t> idx;
    std::vector<ft_part> parts;
    float lo[3] = {}, hi[3] = {};      // the box round its vertices
};

struct TextureData {
    int width = 0, height = 0;
    bool srgb = true;
    std::vector<uint8_t> rgba;
};

// A mesh's triangles, kept to hit it by (FT_IN_MESH). Big ones aren't kept: they're hit by their box.
constexpr size_t kMostHitIndices = 60000;
struct HitMesh {
    std::vector<float> pos;
    std::vector<uint32_t> idx;
};

class Upload;

// Optional incremental upload path. The app owns the handle from Begin
// through disconnect, even when a transfer or its final mip generation fails.
struct TextureStream {
    virtual ~TextureStream() = default;
    virtual uint32_t Begin(int width, int height) = 0;
    virtual bool Rows(uint32_t handle, int width, int y, int count, const uint8_t *pixels) = 0;
    virtual bool Finish(uint32_t handle, int width, int height) = 0;
};

// Where meshes and textures live once taken: a handle each, 0 for none.
class Gpu {
public:
    virtual ~Gpu() = default;
    virtual TextureStream *Stream() { return nullptr; }
    virtual uint32_t Mesh(const MeshData &m) = 0;
    virtual uint32_t Texture(const TextureData &t) = 0;
    virtual void FreeMesh(uint32_t handle) = 0;
    virtual void FreeTexture(uint32_t handle) = 0;
};

// A material with its textures as the Gpu's handles.
struct Material {
    ft_material m{};
    uint32_t base = 0, emissive = 0, normal = 0, mr = 0;
};

// One thing to draw: a mesh at `world`, each part with its material.
struct Draw {
    M world;
    uint32_t mesh = 0;                     // the Gpu's handle
    std::vector<ft_part> parts;
    std::vector<Material> mats;            // per part (FT_MAT_ flags 0 and white: none given)
    float opacity = 1;
    float lo[3], hi[3];                    // the mesh's box, its own space
    // What lights up with it: an app's entity with a hover effect (it, or one it's under; 0:
    // none), or a part of framespace's own (chrome::Part, 0: none).
    uint64_t app = 0;
    uint32_t scene = 0, lights = 0, part = 0;
    bool handsStop = true;   // its app lets a drawn hand stop at it (FT_HANDS_STOP, solids.cpp)
    // How lit up it is (glow.h): pointed at, and pressed, 0 to 1 each, brightest round `spot` (in
    // the room) within `reach` metres.
    float hover = 0, press = 0, spot[3] = {}, reach = 0.1f;
    // Its scene's origin and the way the scene faces (+z), in the room: see-through draws are
    // drawn scene by scene, farthest first, and in a scene from its back to its front, so a
    // window's layers go over its glass in the order they stand. A zero `facing`: by its middle.
    float origin[3] = {}, facing[3] = {};
    // Stamps `origin` and `facing` from a scene's pose.
    void InScene(const M &pose);
    // What of it is drawn: the part inside `clipLo` to `clipHi` in the space `sceneInverse` takes
    // the room to (none given, as for framespace's own bars: all of it).
    M sceneInverse;
    float clipLo[3] = {-1e30f, -1e30f, -1e30f}, clipHi[3] = {1e30f, 1e30f, 1e30f};
    // Cut to an app's scene: its Bounds, from its pose, kind and box.
    void Clip(const M &pose, uint32_t kind, const float lo[3], const float hi[3]);
    // Precomputed per world version by World::Draws(): 3x3 inverse-transpose of world, and scene clip state (0 unknown, 1 inside, 2 across, 3 outside).
    float normal[9] = {};
    bool hasNormal = false;
    uint8_t clipState = 0;
};

// What of a scene's content shows and takes input: its box, as visionOS cuts a volume's content
// to its bounds. A window's content may stand out from it or sink behind it by kWindowDepth (a
// window's own depth is often 0). In the scene's own space, a millimetre over (kClipMargin): a
// face or a flat target on the box itself, taken to the room and back in floats, lands either
// side of it, and would draw torn or be missed.
constexpr float kWindowDepth = 0.25f;
constexpr float kClipMargin = 1e-3f;
inline void Bounds(uint32_t kind, const float lo[3], const float hi[3], float outLo[3], float outHi[3]) {
    for (int k = 0; k < 3; ++k) outLo[k] = lo[k], outHi[k] = hi[k];
    if (kind == FT_WINDOW) outLo[2] = std::min(lo[2], -kWindowDepth), outHi[2] = std::max(hi[2], kWindowDepth);
    for (int k = 0; k < 3; ++k) outLo[k] -= kClipMargin, outHi[k] += kClipMargin;
}

// Something that can be hit.
struct Target {
    M world;                 // its own space -> the room
    float centre[3], half[3];
    uint32_t shape = 0;      // what of its box is hit: FT_IN_ROUND, FT_IN_CAPSULE, FT_IN_MESH, or 0 for all
    std::shared_ptr<const HitMesh> mesh;   // FT_IN_MESH's
    M scenePose;             // its scene's space -> the room...
    float clipLo[3] = {-1e30f, -1e30f, -1e30f}, clipHi[3] = {1e30f, 1e30f, 1e30f};   // ...and its Bounds there: only what's inside is hit
    uint64_t app = 0;
    uint32_t scene = 0, entity = 0;
    bool input = false;      // it or an entity it's under is an input target: taps go to its app
    uint32_t lights = 0;     // the entity that lights up when it's hit (it, or one it's under), 0 for none
};

// A scene as placed, for the bars framespace draws under it.
struct Placed {
    uint64_t app = 0;
    uint32_t scene = 0;
    uint32_t kind = FT_VOLUME;
    M pose;                  // its own space -> the room
    float lo[3], hi[3];      // its box, its own space
    std::string title;
};

class World;

// One app: what its messages built. Made by World::Join.
class App {
public:
    // One message: its type, the bytes after the header, and the file descriptor that came with
    // it (-1: none; it's taken, and closed). Empty, or why the app is to be hung up on.
    std::string Take(uint16_t type, const void *body, size_t size, int fd, Upload *upload = nullptr);
    // What the server has yet to tell the app, oldest first: apps::Flush takes what it sent.
    std::deque<std::vector<uint8_t>> &Out();

    uint64_t id() const { return id_; }
    const std::string &name() const { return name_; }
    size_t bytes() const { return bytes_; }
    bool greeted() const { return greeted_; }
    // What it asked to be told of the viewer (ft_track_flags).
    uint32_t tracks() const { return tracks_; }

private:
    friend class World;
    struct Mesh {
        uint32_t handle = 0;
        std::vector<ft_part> parts;
        float lo[3], hi[3];
        size_t bytes = 0;
        std::shared_ptr<const HitMesh> hit;   // none for a big one
    };
    struct Tex {
        uint32_t handle = 0;
        size_t bytes = 0;
    };
    struct Entity {
        uint32_t id = 0, scene = 0, parent = 0;
        std::string name;
        M local;
        uint32_t mesh = 0;
        std::vector<uint32_t> mats;
        uint32_t input = 0;
        float centre[3] = {}, half[3] = {};
        bool enabled = true;
        float opacity = 1;
        std::vector<uint32_t> children;
    };
    struct Scene {
        uint32_t id = 0, kind = FT_VOLUME;
        float size[3] = {};
        std::string title;
        M pose;
        bool placed = false;
        float lo[3] = {}, hi[3] = {};   // its box: +- size / 2 for an app's
        std::vector<uint32_t> roots;
    };
    struct Pending {
        uint16_t type;
        std::vector<uint8_t> body;
    };

    App(World &w, uint64_t id) : world_(w), id_(id) {}
    // A change the app sent before it heard its scene was closed: let through, doing nothing.
    bool Late(uint32_t entity) const { return gone_.count(entity) != 0; }
    static void Resize(Scene &sc, const float size[3]);
    std::string Apply(const Pending &p);
    std::string Commit();
    void Send(uint16_t type, const void *body, size_t size);
    void Drop(Entity &e);
    void Heard(uint32_t scene);   // it knows the viewer closed `scene`: the ids held for it are free
    bool Under(uint32_t entity, uint32_t ancestor) const;
    int Depth(uint32_t entity) const;    // it and the entities it's under
    int Height(uint32_t entity) const;   // it and the deepest line of entities under it
    void FreeAll();

    World &world_;
    uint64_t id_;
    std::string name_;
    bool greeted_ = false, watchesActivity_ = false, dragPoses_ = false;
    bool handsStop_ = true;   // FT_HANDS_STOP
    void Activity(bool active);
    uint32_t tracks_ = 0;
    size_t bytes_ = 0;
    std::unordered_map<uint32_t, Mesh> meshes_;
    // A committed material can name an ID before its texture arrives.
    // Only textures_ is visible to the renderer, even while peers redraw.
    std::unordered_map<uint32_t, Tex> textures_, incomingTextures_;
    std::unordered_map<uint32_t, Material> materials_;
    std::unordered_map<uint32_t, Entity> entities_;
    // Scenes the viewer closed, until the app hears and sends SCENE_GONE, and the entities that
    // went with them, until the app takes their ids back: what the app sends them meanwhile is
    // late, not wrong (it can't have heard yet), so it's ignored rather than hung up on.
    std::set<uint32_t> closed_;
    std::map<uint32_t, uint32_t> gone_;   // id -> the closed scene it went with, freed by Heard
    std::map<uint32_t, Scene> scenes_;
    std::vector<Pending> pending_;
    std::deque<std::vector<uint8_t>> out_;
};

// Where a new scene is put: given its size, the place in the room for its own space. The caller
// works it out from the head.
// Where a new scene stands, given the scenes already there.
using Placer = M (*)(void *ctx, uint32_t kind, const float size[3], const std::vector<Placed> &taken);

class World {
public:
    explicit World(Gpu &gpu) : gpu_(gpu) {}
    ~World();

    App &Join();
    void SetActive(bool active);
    // Every app's content freed, the apps kept: before the GPU goes.
    void Clear();
    void Leave(App &app);
    App *Find(uint64_t id);

    // Where new scenes go (none: 1.2 m ahead of the room's middle, at eye height).
    void PlaceWith(Placer p, void *ctx) { placer_ = p, placerCtx_ = ctx; }

    // A scene made by framespace itself (an admin command): a mesh with its materials, in the
    // scene's own space, the scene's box `lo` to `hi`. Owned by the app `owner` (Join it first).
    // False with `why`.
    bool Make(App &owner, uint32_t scene, const std::string &title, const MeshData &mesh, const std::vector<ft_material> &mats,
              const std::vector<TextureData> &textures, std::string &why);

    // Moves a scene; tells its app.
    bool Move(uint64_t app, uint32_t scene, const M &pose);
    // Takes a scene away and tells its app (the close button).
    bool Close(uint64_t app, uint32_t scene);

    // Every enabled entity with a mesh, in the room.
    std::vector<Draw> Draws() const;
    std::vector<Target> Targets() const;
    std::vector<Placed> Scenes() const;
    // Sends a tap or drag to an app.
    bool DragPoses(uint64_t app, uint32_t scene);
    void Event(uint64_t app, const ft_ev_event &ev);

    // An app that's told where the viewer is, and the immersive scene it's told in.
    struct Watcher {
        uint64_t app;
        uint32_t scene, flags;   // ft_track_flags
        M pose;                  // the scene's own space -> the room
    };
    std::vector<Watcher> Watchers() const;
    // Tells it, unless it has yet to take what it was sent before.
    void Tracked(uint64_t app, const ft_ev_tracked &ev);

    // Bumped on every change to what's drawn: a commit, a move, an app leaving.
    uint64_t version() const { return version_; }
    size_t apps() const { return apps_.size(); }
    Gpu &gpu() { return gpu_; }

private:
    friend class App;
    struct SceneFrame {
        M inverse;
        bool hasInverse = false;
        float origin[3] = {}, facing[3] = {};
        float clipLo[3] = {-1e30f, -1e30f, -1e30f}, clipHi[3] = {1e30f, 1e30f, 1e30f};
    };
    static SceneFrame MakeSceneFrame(const M &pose, uint32_t kind, const float lo[3], const float hi[3]);
    M PlaceNew(uint32_t kind, const float size[3]);
    void Walk(const App &a, const App::Scene &s, const SceneFrame &sf, uint32_t id, const M &parent, float opacity, bool input, uint32_t lights,
              std::vector<Draw> *draws, std::vector<Target> *targets) const;

    Gpu &gpu_;
    bool active_ = true;
    uint64_t next_ = 1, version_ = 0;
    mutable uint64_t drawsVersion_ = ~0ull, targetsVersion_ = ~0ull;
    mutable std::vector<Draw> cachedDraws_;
    mutable std::vector<Target> cachedTargets_;
    std::vector<std::unique_ptr<App>> apps_;
    Placer placer_ = nullptr;
    void *placerCtx_ = nullptr;
};

}  // namespace world
