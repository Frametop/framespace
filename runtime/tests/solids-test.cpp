// What of the shared space ft-handview is told is round the hands (runtime/solids.h): which things,
// their meshes' files, and when it's told. No SteamVR or GPU.
#include "../solids.h"

#include <dirent.h>
#include <poll.h>
#include <sys/stat.h>

#include <cmath>
#include <memory>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

struct CountingGpu : world::Gpu {
    uint32_t next = 1;
    uint32_t Mesh(const world::MeshData &) override { return next++; }
    uint32_t Texture(const world::TextureData &) override { return next++; }
    void FreeMesh(uint32_t) override {}
    void FreeTexture(uint32_t) override {}
};

static handcut::Hand hand(float x, float y, float z) {
    handcut::Hand h{};
    for (int j = 0; j < 21; ++j) h.p[j][0] = x + 0.004f * float(j % 5), h.p[j][1] = y + 0.004f * float(j / 5), h.p[j][2] = z;
    return h;
}

// A cube's shape, half a metre each way, in two parts: four triangles and eight.
static world::MeshData cube() {
    world::MeshData m;
    for (int i = 0; i < 8; ++i) m.pos.insert(m.pos.end(), {i & 1 ? 0.5f : -0.5f, i & 2 ? 0.5f : -0.5f, i & 4 ? 0.5f : -0.5f});
    for (uint32_t k = 0; k < 12; ++k) m.idx.insert(m.idx.end(), {k % 8, (k + 1) % 8, (k + 3) % 8});
    m.parts = {{0, 12, 0}, {12, 24, 1}};
    for (int k = 0; k < 3; ++k) m.lo[k] = -0.5f, m.hi[k] = 0.5f;
    return m;
}

// A box `w` across at (x, y, z) of mesh `mesh`.
static world::Draw box(uint32_t mesh, float x, float y, float z, float w) {
    world::Draw d{};
    d.world = math34::YawAt(0, w, x, y, z);
    d.mesh = mesh, d.opacity = 1, d.parts = cube().parts, d.mats.resize(2);
    for (int k = 0; k < 3; ++k) d.lo[k] = -0.5f, d.hi[k] = 0.5f;
    return d;
}

static std::string text(const std::string &path) {
    std::ifstream f(path);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

static int files(const std::string &dir) {
    int n = 0;
    if (DIR *d = opendir(dir.c_str())) {
        while (const dirent *e = readdir(d)) n += e->d_name[0] != '.';
        closedir(d);
    }
    return n;
}

// The room's eyes are between (0, 1.6, 0), looking down -z.
static const sheetplan::Head head = sheetplan::HeadAt({0, 1.6, 0}, {0, 0, -1});

static void around(const std::string &dir) {
    CountingGpu gpu;
    solids::Shapes shapes(gpu, dir);
    const uint32_t mesh = shapes.Mesh(cube());
    auto of = [&](const std::vector<world::Draw> &draws) { return solids::Around({hand(0, 1.6f, -0.4f)}, draws, head, shapes); };
    check("nothing's written till it's wanted", files(dir) == 0);
    auto got = of({box(mesh, 0, 1.6f, -0.6f, 0.05f)});
    check("a thing by a hand is told, as one", got.size() == 1 && got[0].mesh == mesh && got[0].first == 0 && got[0].count == 36);
    check("...solid, whole, where it is, closed", !got.empty() && got[0].flags == (handsolids::kSolid | handsolids::kStops) && got[0].world[11] == -0.6f && std::fabs(got[0].radius - 0.0433f) < 1e-3);
    handsolids::Mesh back;
    check("...and its shape is in its file", files(dir) == 1 && handsolids::DecodeMesh(text(dir + "/" + handsolids::MeshName(shapes.session(), mesh)), &back) &&
                                                  back.pos == cube().pos && back.idx == cube().idx);
    {
        solids::Shapes other(gpu, dir);
        check("a second server leaves the publisher and its files alone", shapes.publishing() && !other.publishing() && files(dir) == 1);
    }
    struct stat st;
    check("...which no one else can read", stat((dir + "/" + handsolids::MeshName(shapes.session(), mesh)).c_str(), &st) == 0 && (st.st_mode & 077) == 0);
    check("one far off isn't", of({box(mesh, 0.8f, 1.6f, -0.6f, 0.05f)}).empty());
    check("...nor one behind the head, or that can't be seen", of({box(mesh, 0, 1.6f, 0.6f, 0.05f)}).empty() && [&] {
        world::Draw d = box(mesh, 0, 1.6f, -0.6f, 0.05f);
        d.opacity = 0;
        return of({d}).empty();
    }());
    check("no hands, nothing", solids::Around({}, {box(mesh, 0, 1.6f, -0.6f, 0.05f)}, head, shapes).empty());
    world::Draw glass = box(mesh, 0, 1.6f, -0.6f, 0.05f);
    glass.mats[1].m.flags = FT_MAT_BLEND;
    got = of({glass});
    check("what's see-through hides no hand, but is told", got.size() == 2 && got[0].flags == (handsolids::kSolid | handsolids::kStops) && got[0].count == 12 && got[1].flags == 0 && got[1].first == 12);
    glass = box(mesh, 0, 1.6f, -0.6f, 0.05f), glass.opacity = 0.5f;
    got = of({glass});
    check("...and so does what's fading", got.size() == 1 && got[0].flags == 0);
    world::Draw sheet = box(mesh, 0, 1.6f, -0.6f, 0.05f);
    sheet.mats[0].m.flags = sheet.mats[1].m.flags = FT_MAT_DOUBLE_SIDED;
    got = of({sheet});
    check("what's drawn two-sided has no known inside: solid, hands don't stop at it", got.size() == 1 && got[0].flags == handsolids::kSolid);
    world::Draw through = box(mesh, 0, 1.6f, -0.6f, 0.05f);
    through.handsStop = false;
    got = of({through});
    check("an app that lets hands through (FT_HANDS_STOP): solid, hands don't stop at it", got.size() == 1 && got[0].flags == handsolids::kSolid);
    world::Draw cut = box(mesh, 0, 1.6f, -0.6f, 0.05f);
    const float lo[3] = {-0.1f, -0.1f, -0.1f}, hi[3] = {0.1f, 0.1f, 0.1f};
    cut.Clip(math34::YawAt(0, 1, 0, 1.6, -0.6), FT_VOLUME, lo, hi);
    got = of({cut});
    check("one in a volume goes with the volume's box", got.size() == 1 && got[0].flags == (handsolids::kSolid | handsolids::kStops | handsolids::kCut) && std::fabs(got[0].hi[0] - 0.101f) < 1e-4);
    std::vector<world::Draw> many(handsolids::kMost + 30, box(mesh, 0.05f, 1.6f, -0.6f, 0.05f));
    many.push_back(box(mesh, 0, 1.6f, -0.4f, 0.05f));
    got = of(many);
    check("with too many, the nearest the hand are", got.size() == handsolids::kMost && got[0].world[11] == -0.4f);
    check("a mesh nobody gave has none", of({box(99, 0, 1.6f, -0.6f, 0.05f)}).empty());
    shapes.FreeMesh(mesh);
    check("a mesh that's gone takes its file along", files(dir) == 0 && of({box(mesh, 0, 1.6f, -0.6f, 0.05f)}).empty());
}

static void coarse() {
    world::MeshData ball;   // more than fits
    const uint32_t n = 320;
    for (uint32_t i = 0; i < n; ++i)
        for (uint32_t k = 0; k < n; ++k) {
            const double a = M_PI * i / (n - 1), b = 2 * M_PI * k / (n - 1);
            ball.pos.insert(ball.pos.end(), {float(std::sin(a) * std::cos(b)), float(std::cos(a)), float(std::sin(a) * std::sin(b))});
        }
    for (uint32_t i = 0; i + 1 < n; ++i)
        for (uint32_t k = 0; k + 1 < n; ++k) {
            const uint32_t at = i * n + k;
            ball.idx.insert(ball.idx.end(), {at, at + 1, at + n, at + 1, at + n + 1, at + n});
        }
    for (int k = 0; k < 3; ++k) ball.lo[k] = -1, ball.hi[k] = 1;
    const uint32_t half = uint32_t(ball.idx.size() / 2);
    ball.parts = {{0, half, 0}, {half, uint32_t(ball.idx.size()) - half, 1}};
    const solids::Shape s = solids::ShapeOf(ball);
    check("a mesh that's too much is made coarser, till it fits", s.mesh.idx.size() > 3000 && s.mesh.idx.size() <= handsolids::kMostIndices &&
                                                                      s.mesh.pos.size() / 3 <= handsolids::kMostVertices);
    bool round = true;
    for (size_t i = 0; i + 2 < s.mesh.pos.size(); i += 3) round = round && std::fabs(std::hypot(s.mesh.pos[i], s.mesh.pos[i + 1], s.mesh.pos[i + 2]) - 1) < 0.01f;
    check("...and stays its shape", round);
    const solids::Run a = s.runs.at(0), b = s.runs.at(half);
    check("...its parts apart", a.first == 0 && b.first == a.count && a.count + b.count == s.mesh.idx.size());
}

static void told() {
    const int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK, 0);
    sockaddr_un at;
    const std::string name = "ft_solids_test_" + std::to_string(getpid());
    const socklen_t len = ft_sock_addr(name.c_str(), &at);
    check("a socket to hear it on", bind(fd, reinterpret_cast<sockaddr *>(&at), len) == 0);
    auto heard = [&] {
        char buf[handsolids::kMaxBytes];
        const ssize_t n = recv(fd, buf, sizeof buf, 0);
        handsolids::List l;
        return n > 0 && l.Take(buf, size_t(n), 0) ? int(l.things().size()) : -1;
    };
    constexpr int64_t ms = 1'000'000;
    solids::Teller t(name);
    handsolids::Thing thing;
    thing.mesh = 1;
    t.See({}, 0);
    check("with no hands nothing's told", !t.Due(0));
    t.See({hand(0, 1, 0)}, 0);
    check("with one it is", t.Due(0));
    t.Tell(1, {thing}, {}, 0);
    check("...at once", heard() == 1 && !t.Due(5 * ms) && t.Due(20 * ms));
    t.Tell(1, {thing}, {}, 20 * ms);
    check("...the same again only now and then", heard() == -1 && (t.Tell(1, {thing}, {}, 160 * ms), heard() == 1));
    thing.world[3] = 1;
    t.Tell(1, {thing}, {}, 180 * ms);
    check("...and a change when there is one", heard() == 1);
    t.See({}, 300 * ms);
    check("a hand that's lost is there a moment yet", t.hands().size() == 1 && t.Due(300 * ms));
    t.See({}, 900 * ms);
    check("...and then isn't: told once", t.hands().empty() && t.Due(900 * ms) && (t.Tell(1, {}, {}, 900 * ms), heard() == 0) && !t.Due(1000 * ms));
    check("nobody to tell, nothing to do", !solids::Teller("").Due(0));

    // the planes go with the hands, near things or not (a hand in the gap between two apps)
    auto planes = [&] {
        char buf[handsolids::kMaxBytes];
        const ssize_t n = recv(fd, buf, sizeof buf, 0);
        handsolids::List l;
        return n > 0 && l.Take(buf, size_t(n), 0) ? int(l.planes(0).size()) : -1;
    };
    handfront::Plane sheet, detail;
    sheet.at[2] = -1, sheet.out[2] = 1, detail.at[2] = -0.4f, detail.out[2] = 1;
    solids::Teller p(name);
    p.See({hand(0, 1, 0)}, 0);
    p.Tell(1, {}, {sheet, detail}, 0);
    check("near nothing, a hand still has the planes", planes() == 2);
    p.Tell(1, {}, {sheet, detail}, 20 * ms);
    check("...again only now and then", planes() == -1 && (p.Tell(1, {}, {sheet, detail}, 160 * ms), planes() == 2));
    p.Tell(1, {}, {}, 180 * ms);
    check("...and none when the space is out of sight: said once", planes() == 0 && (p.Tell(1, {}, {}, 400 * ms), planes() == -1));
    p.See({}, 1000 * ms);
    p.Tell(1, {}, {sheet}, 1000 * ms);
    check("no hands, no planes: nothing more to say", planes() == -1);
    close(fd);
}

// A server started while the last one still holds the folder (in its idle exit) takes it once it's
// free, and has every mesh shape it was given meanwhile.
static void takeover(const std::string &dir) {
    CountingGpu gpu;
    auto first = std::make_unique<solids::Shapes>(gpu, dir);
    solids::Shapes second(gpu, dir);
    const uint32_t mesh = second.Mesh(cube());
    check("a second server waits for the folder", first->Own(0) && !second.publishing() && !second.Own(2'000'000'000));
    check("...and writes nothing there", solids::Around({hand(0, 1.6f, -0.4f)}, {box(mesh, 0, 1.6f, -0.6f, 0.05f)}, head, second).empty());
    first.reset();
    check("...trying no more than once a second", !second.Own(2'500'000'000));
    check("...then takes it", second.Own(3'000'000'000) && second.publishing());
    const auto got = solids::Around({hand(0, 1.6f, -0.4f)}, {box(mesh, 0, 1.6f, -0.6f, 0.05f)}, head, second);
    check("...with the shapes it was given before", got.size() == 1 && files(dir) == 1);
}

// A server out of sight lets the folder go (Release) for another runtime's server in view, which
// takes it; and back again, under a new session, its files written again.
static void handoff(const std::string &dir) {
    CountingGpu gpu;
    solids::Shapes hidden(gpu, dir), shown(gpu, dir);
    const uint32_t a = hidden.Mesh(cube()), b = shown.Mesh(cube());
    auto near = [&](solids::Shapes &s, uint32_t mesh) { return solids::Around({hand(0, 1.6f, -0.4f)}, {box(mesh, 0, 1.6f, -0.6f, 0.05f)}, head, s); };
    check("the first one up has the folder", hidden.publishing() && !shown.publishing() && near(hidden, a).size() == 1 && files(dir) == 1);
    const uint64_t before = hidden.session();
    hidden.Release();
    hidden.Release();   // (twice: nothing more)
    check("out of sight, it lets it go and its files with it", !hidden.publishing() && files(dir) == 0 && near(hidden, a).empty());
    check("the one in view takes it", shown.Own(2'000'000'000) && near(shown, b).size() == 1 && files(dir) == 1);
    shown.Release();
    check("back again, under a new session, its files written again",
          hidden.Own(2'000'000'000) && hidden.session() != before && near(hidden, a).size() == 1 && files(dir) == 1 && hidden.Held(a));
}

// The sheet and the detail window both: a hand goes in front of each, and a list with the sheet
// alone is as it was before there could be more.
static void planes() {
    const handfront::Plane sheet{{0, 1, -1.5f}, {0, 0, 1}}, detail{{.2f, 1, -.5f}, {0, .6f, .8f}};
    handsolids::Thing thing;
    thing.mesh = 1;
    const std::string one = handsolids::Encode(7, {thing}, &sheet), both = handsolids::Encode(7, {thing}, {sheet, detail});
    check("one plane is the old list", one == handsolids::Encode(7, {thing}, std::vector<handfront::Plane>{sheet}) &&
          both.size() == one.size() + sizeof(handfront::Plane));
    handsolids::List l;
    check("two are taken", l.Take(both.data(), both.size(), 0) && l.planes(0).size() == 2 && l.planes(0)[1].at[2] == -.5f &&
          l.things().size() == 1 && l.stands() == 1);
    check("the same two again change nothing", l.Take(both.data(), both.size(), 1000) && l.stands() == 1 && l.planes(1000).size() == 2);
    constexpr int64_t ms = 1'000'000;
    check("a window that's gone stays a moment", l.Take(one.data(), one.size(), 10 * ms) && l.stands() == 2 &&
          l.planes(20 * ms).size() == 2 && l.planes(200 * ms).size() == 1);
    const std::string many = handsolids::Encode(7, {thing}, {sheet, detail, detail, detail, detail});
    check("no more than kMostPlanes", handsolids::List().Take(many.data(), many.size(), 0) &&
          many.size() == one.size() + (handsolids::kMostPlanes - 1) * sizeof(handfront::Plane));
    std::string cut = both;
    cut.pop_back();
    check("a list cut short isn't taken", !handsolids::List().Take(cut.data(), cut.size(), 0));
    handfront::Plane bad = detail;
    bad.out[0] = NAN;
    const std::string nan = handsolids::Encode(7, {thing}, {sheet, bad});
    check("nor one with a plane that isn't sound", !handsolids::List().Take(nan.data(), nan.size(), 0));
}

int main() {
    char dir[] = "/tmp/ft-solids-test-XXXXXX";
    if (!mkdtemp(dir)) return 1;
    std::ofstream(std::string(dir) + "/123-4") << "an old one";
    around(dir);
    check("nothing's left behind", files(dir) == 0);
    rmdir(dir);
    coarse();
    takeover(dir);
    handoff(dir);
    told();
    planes();
    std::printf("%s\n", failed ? "FAILED" : "all ok");
    return failed ? 1 : 0;
}
