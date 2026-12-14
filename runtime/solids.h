// The shared space's things round the wearer's hands, for ft-handview to hide the drawn hands
// behind (DESIGN.md, "Hands and depth"; ../hands/solids/handsolids.h has what's sent): which things
// those are, their meshes' files, and telling it. No GPU or SteamVR calls (tests/solids-test.cpp).
#pragma once

#include "../lib/sys/ftsock.h"
#include "../hands/frametop/handcut.h"
#include "../hands/solids/handpose.h"
#include "../hands/solids/handsolids.h"
#include "sheetplan.h"
#include "world.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace solids {

// A run of a mesh's indices.
struct Run {
    uint32_t first = 0, count = 0;
};

// A mesh's shape as ft-handview gets it, and where in it the runs of the mesh's own indices went.
// One with more to it than handsolids allows is made coarser.
struct Shape {
    handsolids::Mesh mesh;
    std::map<uint32_t, Run> runs;   // a part's first index -> its run
};
Shape ShapeOf(const world::MeshData &m);

// Stands between a world and its Gpu, and keeps each mesh's shape, and once ft-handview wants it
// has it in a file too, until the mesh is gone (the hands bend round it: handcontact.h).
class Shapes : public world::Gpu {
public:
    // `dir`: where the files go, locked for the sole publisher. Empty: none are kept. Another server
    // holding it (one still closing, say) leaves this one taking hand input only, until Own takes it.
    Shapes(world::Gpu &gpu, const std::string &dir);
    ~Shapes() override;

    uint32_t Mesh(const world::MeshData &m) override;
    world::TextureStream *Stream() override { return gpu_.Stream(); }
    uint32_t Texture(const world::TextureData &t) override { return gpu_.Texture(t); }
    void FreeMesh(uint32_t handle) override;
    void FreeTexture(uint32_t handle) override { gpu_.FreeTexture(handle); }

    bool publishing() const { return owner_ >= 0; }
    // Takes the folder once it's free, trying at most once a second: whether this one publishes.
    bool Own(int64_t nowNs);
    // Lets the folder go, its files with it, for another server to take: a space out of sight
    // gives it to one in view. Own takes it back, under a new session, its files written again.
    void Release();
    uint64_t session() const { return session_; }
    // Where a part of a mesh is in its file, writing that first if it's yet to be. False when it can't be had.
    bool Part(uint32_t mesh, const ft_part &part, Run *run);
    // A mesh's shape as its file has it, once Part has had it; null otherwise (handcontact.h).
    const handsolids::Mesh *Held(uint32_t mesh) const {
        const auto it = kept_.find(mesh);
        return it == kept_.end() || it->second.file != Kept::kWritten ? nullptr : &it->second.shape.mesh;
    }

private:
    struct Kept {
        Shape shape;
        enum { kNot, kWritten, kFailed } file = kNot;
    };
    std::string File(uint32_t mesh) const { return dir_ + "/" + handsolids::MeshName(session_, mesh); }

    bool Lock();

    world::Gpu &gpu_;
    std::string want_, dir_;   // the folder asked for, and the one written to while it's held
    int owner_ = -1;
    int64_t triedNs_ = 0;
    uint64_t session_ = 0;
    std::map<uint32_t, Kept> kept_;
};

constexpr double kRound = 0.25;   // how far round a hand, in tangents from an eye: the drawn one's may be further on, and fatter

// Those of `draws` that are within kRound of one of `hands`, as `head`'s eyes see them: when
// there's no room for all, those that hide a hand, and the nearest one.
std::vector<handsolids::Thing> Around(const std::vector<handcut::Hand> &hands, const std::vector<world::Draw> &draws, const sheetplan::Head &head, Shapes &shapes);

// The plane a sheet stands in.
handfront::Plane PlaneOf(const sheetplan::Plan &p);

// Tells ft-handview, and knows the hands for a moment after they're lost: it draws them on.
class Teller {
public:
    // `socket`: ft-handview's, or none when empty.
    explicit Teller(const std::string &socket = FT_SOCK_HANDVIEW) : socket_(socket) { to_.name = socket_.c_str(); }
    ~Teller();
    Teller(const Teller &) = delete;
    Teller &operator=(const Teller &) = delete;

    // The hands there are. Before wants() and hands().
    void See(const std::vector<handcut::Hand> &hands, int64_t nowNs);
    const std::vector<handcut::Hand> &hands() const { return hands_; }
    // Something's to be told: there are hands, or just were.
    bool Due(int64_t nowNs) const { return !socket_.empty() && (!hands_.empty() || !told_.empty()) && nowNs - askedNs_ >= kEveryNs; }
    // (`planes`: where the space's pictures stand, the sheet first, or none: told while there are
    // hands, near things or not, and again every kAgainNs)
    void Tell(uint64_t session, const std::vector<handsolids::Thing> &list, const std::vector<handfront::Plane> &planes, int64_t nowNs);
    size_t told() const { return told_.size(); }   // things, last
    // How the drawn hands are to bend round what was told (handpose.h): after each Tell.
    void Bend(uint64_t session, int64_t ns, const std::vector<handpose::Hand> &hands);
    const std::vector<handsolids::Thing> &list() const { return told_; }
    int bent() const { return bent_; }   // joints moved, last

private:
    static constexpr int64_t kEveryNs = 14'000'000;    // at most this often: for each of the hands' frames
    static constexpr int64_t kAgainNs = 150'000'000;   // the same again this often: it's good for kFreshNs
    static constexpr int64_t kLostNs = 500'000'000;

    std::string socket_;
    ft_sock_log to_{FT_SOCK_HANDVIEW, 0, 0, 0};
    int fd_ = -1;
    std::vector<handcut::Hand> hands_;
    std::vector<handsolids::Thing> told_;
    std::string last_;
    int bent_ = 0;
    int64_t seenNs_ = INT64_MIN / 2, askedNs_ = INT64_MIN / 2, saidNs_ = INT64_MIN / 2;
};

}  // namespace solids
