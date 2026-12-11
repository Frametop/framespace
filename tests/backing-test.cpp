// What of the shared space is told to be behind the hands (space/backing.h), and a mesh's
// outermost points (space/corners.h). No SteamVR or GPU.
#include "../backing.h"
#include "../corners.h"

#include <cmath>
#include <cstdio>
#include <map>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

static std::map<uint32_t, std::vector<float>> meshes;
static const std::vector<float> *points(uint32_t mesh) {
    const auto it = meshes.find(mesh);
    return it == meshes.end() ? nullptr : &it->second;
}

static handcut::Hand hand(float x, float y, float z) {
    handcut::Hand h{};
    for (int j = 0; j < 21; ++j) h.p[j][0] = x + 0.004f * float(j % 5), h.p[j][1] = y + 0.004f * float(j / 5), h.p[j][2] = z;
    return h;
}

// A box `w` by `h` by `d` at (x, y, z); mesh 1 is the box's.
static world::Draw box(float x, float y, float z, float w, float h, float d) {
    world::Draw t{};
    t.world = math34::YawAt(0, 1, x, y, z);
    t.world.m[0] = w, t.world.m[5] = h, t.world.m[10] = d;
    t.mesh = 1;
    for (int k = 0; k < 3; ++k) t.lo[k] = -0.5f, t.hi[k] = 0.5f;
    return t;
}

// The room's eyes are between (0, 1.6, 0), looking down -z.
static const sheetplan::Head head = sheetplan::HeadAt({0, 1.6, 0}, {0, 0, -1});
static std::vector<handcontent::Outline> told(const std::vector<world::Draw> &draws) { return backing::Outlines({hand(0, 1.6f, -0.4f)}, draws, head, points); }

// How wide an outline is, and how tall.
static std::pair<float, float> size(const handcontent::Outline &o) {
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    for (size_t i = 0; i < o.size(); i += 3)
        for (size_t k = 0; k < 2; ++k) lo[k] = std::min(lo[k], o[i + k]), hi[k] = std::max(hi[k], o[i + k]);
    return {hi[0] - lo[0], hi[1] - lo[1]};
}

static void outermost() {
    std::vector<float> cube;   // a lattice: its corners, and all that's between them
    for (int x = 0; x < 5; ++x)
        for (int y = 0; y < 5; ++y)
            for (int z = 0; z < 5; ++z) cube.insert(cube.end(), {float(x) / 4 - 0.5f, float(y) / 4 - 0.5f, float(z) / 4 - 0.5f});
    meshes[1] = corners::Of(cube);
    bool all = !meshes[1].empty();
    for (size_t i = 0; i < meshes[1].size(); ++i) all = all && std::fabs(meshes[1][i]) == 0.5f;
    check("a box's outermost points are its corners", all && meshes[1].size() == 24);

    std::vector<float> disc;   // thin
    for (int i = 0; i < 360; ++i)
        for (const float y : {0.f, 0.01f})
            for (const float r : {0.2f, 0.5f}) disc.insert(disc.end(), {r * float(std::cos(i * M_PI / 180)), y, r * float(std::sin(i * M_PI / 180))});
    meshes[2] = corners::Of(disc);
    double gap = 0;   // the widest between one and the next round its rim
    std::vector<double> round;
    bool rim = true;
    for (size_t i = 0; i < meshes[2].size(); i += 3) {
        rim = rim && std::fabs(std::hypot(meshes[2][i], meshes[2][i + 2]) - 0.5f) < 1e-4f;
        round.push_back(std::atan2(meshes[2][i + 2], meshes[2][i]));
    }
    std::sort(round.begin(), round.end());
    for (size_t i = 1; i < round.size(); ++i) gap = std::max(gap, round[i] - round[i - 1]);
    check("a thin disc's are all round its rim", rim && gap < 0.2);
    check("a mesh with nothing in it has none", corners::Of({}).empty());
}

static void outlines() {
    auto o = told({box(0, 1.6f, -0.6f, 0.2f, 0.1f, 0.0001f)});
    check("what's behind a hand is told of, as each eye sees it", o.size() == 2 && o[0].size() == 12);
    check("...just as big as it is", o.size() == 2 && std::fabs(size(o[0]).first - 0.2f) < 0.002f && std::fabs(size(o[0]).second - 0.1f) < 0.002f);
    check("so is what's in front of it", told({box(0, 1.6f, -0.2f, 0.05f, 0.05f, 0.05f)}).size() == 2);
    check("not what's far from it", told({box(0.6f, 1.6f, -0.6f, 0.1f, 0.1f, 0.1f)}).empty());
    check("nor behind the head", told({box(0, 1.6f, 0.6f, 0.2f, 0.2f, 0.2f)}).empty());
    check("nothing, with no hands", backing::Outlines({}, {box(0, 1.6f, -0.6f, 0.2f, 0.2f, 0.2f)}, head, points).empty());
    check("what's all inside another isn't told of", told({box(0, 1.6f, -0.599f, 0.05f, 0.05f, 0), box(0, 1.6f, -0.6f, 0.2f, 0.2f, 0)}).size() == 2);
    check("two apart are both", told({box(-0.1f, 1.6f, -0.6f, 0.1f, 0.1f, 0.1f), box(0.1f, 1.6f, -0.6f, 0.1f, 0.1f, 0.1f)}).size() == 4);
    world::Draw gone = box(0, 1.6f, -0.6f, 0.2f, 0.2f, 0.2f);
    gone.opacity = 0;
    check("nor what's not seen", told({gone}).empty());
    gone.opacity = 1, gone.mesh = 9;
    check("nor a mesh that's gone", told({gone}).empty());

    world::Draw cut = box(0, 1.6f, -0.6f, 1, 0.1f, 0.0001f);   // its scene's bounds end 5 cm each side of it
    math34::Inverse(math34::YawAt(0, 1, 0, 1.6, -0.6), cut.sceneInverse);
    for (int k = 0; k < 3; ++k) cut.clipLo[k] = -0.05f, cut.clipHi[k] = 0.05f;
    o = told({cut});
    check("a thing is cut to its scene", o.size() == 2 && std::fabs(size(o[0]).first - 0.1f) < 0.003f);

    o = told({box(0, 1.6f, 0, 20, 20, 20)});   // all round the head
    bool over = o.size() == 2;
    for (const auto &one : o) {
        const auto s = size(one);
        over = over && s.first > 2 && s.second > 2;
    }
    check("one all round the head is behind all that's in sight", over);
}

int main() {
    outermost();
    outlines();
    std::printf("%s\n", failed ? "FAILED" : "all right");
    return failed != 0;
}
