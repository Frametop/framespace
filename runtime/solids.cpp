// The shared space's things round the wearer's hands, for ft-handview (solids.h).
#include "solids.h"

#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace solids {

namespace {

using avatar::Vec;
using handsolids::Thing;
using sheetplan::Look;
using sheetplan::Rect;

// What's not a whole number of triangles of its own, or beyond the mesh's indices, isn't a run.
bool Sound(const ft_part &p, const world::MeshData &m) { return p.count % 3 == 0 && p.first <= m.idx.size() && p.count <= m.idx.size() - p.first; }

// A mesh's shape with its vertices gathered into a grid, `cells` along its longest side.
Shape Gathered(const world::MeshData &m, int cells) {
    Shape out;
    float side = 1e-6f;
    for (int k = 0; k < 3; ++k) side = std::max(side, m.hi[k] - m.lo[k]);
    const float cell = side / float(cells);
    std::map<std::array<int, 3>, uint32_t> at;
    std::vector<uint32_t> to(m.pos.size() / 3), of;   // a vertex -> its cell's, and how many are in that
    for (size_t i = 0; i < to.size(); ++i) {
        std::array<int, 3> c;
        for (int k = 0; k < 3; ++k) c[size_t(k)] = int(std::floor((m.pos[i * 3 + size_t(k)] - m.lo[k]) / cell));
        const auto found = at.emplace(c, uint32_t(of.size()));
        if (found.second) of.push_back(0), out.mesh.pos.insert(out.mesh.pos.end(), 3, 0.f);
        to[i] = found.first->second;
        ++of[to[i]];
        for (size_t k = 0; k < 3; ++k) out.mesh.pos[to[i] * 3 + k] += m.pos[i * 3 + k];
    }
    for (size_t i = 0; i < of.size(); ++i)
        for (size_t k = 0; k < 3; ++k) out.mesh.pos[i * 3 + k] /= float(of[i]);
    for (const ft_part &p : m.parts) {
        if (!Sound(p, m)) continue;
        Run run{uint32_t(out.mesh.idx.size()), 0};
        for (uint32_t i = p.first; i + 2 < p.first + p.count; i += 3) {
            const uint32_t a = to[m.idx[i]], b = to[m.idx[i + 1]], c = to[m.idx[i + 2]];
            if (a != b && b != c && c != a) out.mesh.idx.insert(out.mesh.idx.end(), {a, b, c}), run.count += 3;
        }
        out.runs[p.first] = run;
    }
    return out;
}

bool Fits(const handsolids::Mesh &m) { return m.pos.size() / 3 <= handsolids::kMostVertices && m.idx.size() <= handsolids::kMostIndices; }

// `path` written whole, or not at all.
bool Write(const std::string &path, const std::string &data) {
    const std::string tmp = path + ".new";
    const int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return false;
    size_t put = 0;
    for (ssize_t n; put < data.size() && (n = write(fd, data.data() + put, data.size() - put)) > 0;) put += size_t(n);
    const bool ok = close(fd) == 0 && put == data.size() && rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) unlink(tmp.c_str());
    return ok;
}

// The files a folder has (no folders): an framespace that was killed left its own.
void Empty(const std::string &dir) {
    DIR *d = opendir(dir.c_str());
    if (!d) return;
    while (const dirent *e = readdir(d))
        if (std::isdigit(static_cast<unsigned char>(e->d_name[0]))) unlink((dir + "/" + e->d_name).c_str());
    closedir(d);
}

Vec From(const Look &look, int e, const float p[3]) {
    const Vec v = Vec{p[0], p[1], p[2]} - look.eye[e];
    return {v.dot(look.right), v.dot(look.up), v.dot(look.ahead)};
}

// What's round each hand, as an eye sees it.
std::vector<Rect> Round(const std::vector<handcut::Hand> &hands, const Look &look, int e) {
    std::vector<Rect> round;
    for (const handcut::Hand &h : hands) {
        Rect r;
        for (const auto &joint : h.p) {
            const Vec v = From(look, e, joint);
            if (v.z > sheetplan::kClip) r.Take(v.x / v.z, v.y / v.z);
        }
        if (r.x1 >= r.x0) round.push_back({r.x0 - kRound, r.x1 + kRound, r.y0 - kRound, r.y1 + kRound});
    }
    return round;
}

bool Meet(const Rect &a, const Rect &b) { return a.x0 < b.x1 && a.x1 > b.x0 && a.y0 < b.y1 && a.y1 > b.y0; }

// Where a thing is: all of a Thing but which of its mesh's triangles.
Thing Placed(const world::Draw &d) {
    Thing t;
    t.mesh = d.mesh;
    std::memcpy(t.world, d.world.m, sizeof t.world);
    if (d.clipLo[0] > -1e29f) {
        t.flags |= handsolids::kCut;
        std::memcpy(t.scene, d.sceneInverse.m, sizeof t.scene);
        std::memcpy(t.lo, d.clipLo, sizeof t.lo), std::memcpy(t.hi, d.clipHi, sizeof t.hi);
    }
    float mid[3];
    for (int k = 0; k < 3; ++k) mid[k] = (d.lo[k] + d.hi[k]) / 2;
    math34::Apply(d.world, mid, t.mid);
    for (int i = 0; i < 8; ++i) {
        float c[3] = {(i & 1) ? d.hi[0] : d.lo[0], (i & 2) ? d.hi[1] : d.lo[1], (i & 4) ? d.hi[2] : d.lo[2]};
        math34::Apply(d.world, c, c);
        t.radius = std::max(t.radius, std::hypot(c[0] - t.mid[0], c[1] - t.mid[1], c[2] - t.mid[2]));
    }
    return t;
}

// Whether a part of a thing hides what's behind it, all of it.
bool Solid(const world::Draw &d, size_t part) { return d.opacity >= 0.999f && !(d.mats[part].m.flags & (FT_MAT_BLEND | FT_MAT_MASK)); }

float Away(const Thing &t, const std::vector<handcut::Hand> &hands) {
    float least = 1e9f;
    for (const handcut::Hand &h : hands)
        for (const auto &j : h.p) least = std::min(least, std::hypot(j[0] - t.mid[0], j[1] - t.mid[1], j[2] - t.mid[2]) - t.radius);
    return least;
}

}  // namespace

Shape ShapeOf(const world::MeshData &m) {
    Shape s;
    if (m.pos.size() / 3 <= handsolids::kMostVertices && m.idx.size() <= handsolids::kMostIndices) {
        s.mesh.pos = m.pos, s.mesh.idx = m.idx;
        for (const ft_part &p : m.parts)
            if (Sound(p, m)) s.runs[p.first] = {p.first, p.count};
        return s;
    }
    for (int cells = 160; cells >= 10; cells = cells * 2 / 3) {
        s = Gathered(m, cells);
        if (Fits(s.mesh)) return s;
    }
    return Shape{};
}

Shapes::Shapes(world::Gpu &gpu, const std::string &dir) : gpu_(gpu), want_(dir) {
    if (want_.empty()) return;
    mkdir(want_.c_str(), 0700);
    if (!Lock())
        std::fprintf(stderr, "space: hand mesh directory unavailable or already in use, hand occlusion waits for it\n");
}

// Handview consumes one stream. A second server can still take hand input, but must neither replace
// that stream nor remove its mesh files while the first has them. Until 2026-12-14 it gave up for
// good, and a server started while the last was in its idle exit had no hand occlusion all session.
// And one out of sight lets it go (Release), so another runtime's server in view has it: on
// 2026-12-14 a hidden Blocks held it while FishSlop, from the checkout's runtime, had none.
bool Shapes::Lock() {
    const int fd = open(want_.c_str(), O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    if (fd < 0 || flock(fd, LOCK_EX | LOCK_NB) != 0) {
        if (fd >= 0) close(fd);
        return false;
    }
    owner_ = fd, dir_ = want_;
    Empty(dir_);
    timespec t;   // a new session each time it's had: ft-handview never mixes up two holds' files
    clock_gettime(CLOCK_REALTIME, &t);
    session_ = uint64_t(t.tv_sec) * 1'000'000'000 + uint64_t(t.tv_nsec);
    return true;
}

void Shapes::Release() {
    if (owner_ < 0) return;
    for (auto &k : kept_) {
        if (k.second.file == Kept::kWritten) unlink(File(k.first).c_str());
        k.second.file = Kept::kNot;
    }
    close(owner_), owner_ = -1;
}

bool Shapes::Own(int64_t nowNs) {
    if (owner_ >= 0 || want_.empty()) return owner_ >= 0;
    if (nowNs - triedNs_ < 1'000'000'000) return false;
    triedNs_ = nowNs;
    if (!Lock()) return false;
    std::fprintf(stderr, "space: hand mesh directory free now, hand occlusion on\n");
    return true;
}

Shapes::~Shapes() {
    for (const auto &k : kept_)
        if (k.second.file == Kept::kWritten) unlink(File(k.first).c_str());
    if (owner_ >= 0) close(owner_);
}

uint32_t Shapes::Mesh(const world::MeshData &m) {
    const uint32_t handle = gpu_.Mesh(m);
    if (handle && !want_.empty()) kept_[handle].shape = ShapeOf(m);   // kept while waiting for the folder too
    return handle;
}

void Shapes::FreeMesh(uint32_t handle) {
    gpu_.FreeMesh(handle);
    const auto it = kept_.find(handle);
    if (it == kept_.end()) return;
    if (it->second.file == Kept::kWritten) unlink(File(handle).c_str());
    kept_.erase(it);
}

bool Shapes::Part(uint32_t mesh, const ft_part &part, Run *run) {
    if (owner_ < 0) return false;   // (no folder of its own to write to yet)
    const auto it = kept_.find(mesh);
    if (it == kept_.end()) return false;
    Kept &k = it->second;
    const auto at = k.shape.runs.find(part.first);
    if (at == k.shape.runs.end() || !at->second.count) return false;
    if (k.file == Kept::kNot) {
        k.file = Write(File(mesh), handsolids::EncodeMesh(k.shape.mesh)) ? Kept::kWritten : Kept::kFailed;
        if (k.file == Kept::kFailed) std::fprintf(stderr, "space: can't write %s: the hands won't go behind what's drawn from it\n", File(mesh).c_str());
    }
    *run = at->second;
    return k.file == Kept::kWritten;
}

std::vector<Thing> Around(const std::vector<handcut::Hand> &hands, const std::vector<world::Draw> &draws, const sheetplan::Head &head, Shapes &shapes) {
    std::vector<Thing> out;
    if (hands.empty()) return out;
    const Look look(head);
    const std::vector<Rect> round[2] = {Round(hands, look, 0), Round(hands, look, 1)};
    const Rect lens[2] = {sheetplan::Lens(head, 0, sheetplan::kMargin), sheetplan::Lens(head, 1, sheetplan::kMargin)};
    for (const world::Draw &d : draws) {
        if (d.opacity < 0.02f) continue;
        bool near = false;
        for (int e = 0; e < 2 && !near; ++e) {
            const sheetplan::Sight s(d, look, e, lens[e]);
            near = s.some() && std::any_of(round[e].begin(), round[e].end(), [&](const Rect &r) { return Meet(s.box, r); });
        }
        if (!near) continue;
        Thing t = Placed(d);
        const uint32_t cut = t.flags;
        for (size_t p = 0; p < d.parts.size(); ++p) {
            Run run;
            if (!shapes.Part(d.mesh, d.parts[p], &run)) continue;
            const uint32_t stops = d.handsStop && !(d.mats[p].m.flags & FT_MAT_DOUBLE_SIDED) ? uint32_t(handsolids::kStops) : 0u;
            t.flags = cut | (Solid(d, p) ? handsolids::kSolid | stops : 0u);
            if (!out.empty() && p > 0 && out.back().mesh == t.mesh && out.back().flags == t.flags && out.back().first + out.back().count == run.first &&
                !std::memcmp(out.back().world, t.world, sizeof t.world)) {
                out.back().count += run.count;   // the parts of one thing, one after another
                continue;
            }
            t.first = run.first, t.count = run.count;
            out.push_back(t);
        }
    }
    if (out.size() > handsolids::kMost) {
        std::vector<std::pair<float, size_t>> by;
        for (size_t i = 0; i < out.size(); ++i) by.push_back({Away(out[i], hands) + (out[i].flags & handsolids::kSolid ? 0 : 100), i});
        std::sort(by.begin(), by.end());
        std::vector<Thing> best;
        for (size_t i = 0; i < handsolids::kMost; ++i) best.push_back(out[by[i].second]);
        out.swap(best);
    }
    return out;
}

handfront::Plane PlaneOf(const sheetplan::Plan &p) {
    const Vec at = p.centre, out = p.out;
    return {{float(at.x), float(at.y), float(at.z)}, {float(out.x), float(out.y), float(out.z)}};
}

Teller::~Teller() {
    if (fd_ >= 0) close(fd_);
}

void Teller::Bend(uint64_t session, int64_t ns, const std::vector<handpose::Hand> &hands) {
    std::string msg = handpose::Encode(session, ns, hands);
    if (fd_ < 0) fd_ = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    ft_sock_send_logged(fd_, &to_, msg.data(), msg.size(), MSG_DONTWAIT);
    bent_ = 0;
    for (const handpose::Hand &h : hands) bent_ += h.contacts;
}

void Teller::See(const std::vector<handcut::Hand> &hands, int64_t nowNs) {
    if (!hands.empty()) hands_ = hands, seenNs_ = nowNs;
    else if (nowNs - seenNs_ > kLostNs) hands_.clear();
}

void Teller::Tell(uint64_t session, const std::vector<Thing> &list, const std::vector<handfront::Plane> &planes, int64_t nowNs) {
    askedNs_ = nowNs;
    // The planes go with the hands, things near them or not: a hand in the gap between two apps, near
    // nothing, still has to come in front of the detail window standing at what's looked at (until
    // 2026-12-14 an empty list dropped them, and ft-handview's went stale).
    const bool none = list.empty() && (hands_.empty() || planes.empty());
    std::string msg = handsolids::Encode(session, list, hands_.empty() ? std::vector<handfront::Plane>{} : planes);
    told_ = list;
    if (msg == last_ && (none || nowNs - saidNs_ < kAgainNs)) return;   // (nothing there is said once)
    if (fd_ < 0) fd_ = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    ft_sock_send_logged(fd_, &to_, msg.data(), msg.size(), MSG_DONTWAIT);
    last_ = std::move(msg), saidNs_ = nowNs;
}

}  // namespace solids
