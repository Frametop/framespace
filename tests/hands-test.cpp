// The wearer's hands as the shared space has them: held steady (space/steady.h), when they
// pinch (space/pinching.h), and what goes over them (space/front.h). No SteamVR or GPU.
#include "../front.h"
#include "../pinching.h"
#include "../steady.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

static constexpr int64_t kMs = 1'000'000;

// A flat right hand, fingers up, its wrist at (x, y, z), its thumb's tip `gap` from its index's.
static handcut::Hand hand(float x, float y, float z, int64_t ns, float gap = 0.08f) {
    handcut::Hand h{};
    h.id = 7, h.right = true, h.fit = true, h.confidence = 1, h.captureNs = ns;
    for (int j = 1; j < 21; ++j) {
        const int finger = (j - 1) / 4, along = (j - 1) % 4;
        h.p[j][0] = -0.04f + 0.02f * float(finger), h.p[j][1] = 0.05f + 0.025f * float(along);
    }
    h.p[4][0] = h.p[8][0] - gap, h.p[4][1] = h.p[8][1];
    for (int j = 0; j < 21; ++j) h.p[j][0] += x, h.p[j][1] += y, h.p[j][2] += z, h.q[j][3] = 1, h.radius[j] = 0.008f;
    h.pinchD[0] = gap;
    for (int k = 0; k < 3; ++k) h.contact[k] = (h.p[4][k] + h.p[8][k]) / 2;
    return h;
}

static double apart(const float a[3], const float b[3]) { return std::hypot(double(a[0]) - b[0], double(a[1]) - b[1], double(a[2]) - b[2]); }

static void held() {
    std::mt19937 any(1);
    std::normal_distribution<float> wander(0, 0.0013f);   // each way: 2.25 mm rms
    auto noisy = [&](handcut::Hand h) {
        for (auto &p : h.p)
            for (float &v : p) v += wander(any);
        return h;
    };
    steady::Steady s;
    double raw = 0, out = 0;
    int n = 0;
    for (int i = 0; i < 600; ++i) {   // 10 s at rest
        const handcut::Hand still = hand(0, 1, 0, 1 + i * 17 * kMs), seen = noisy(still);
        s.Tick({seen});
        if (i < 60) continue;
        raw += std::pow(apart(seen.p[8], still.p[8]), 2), out += std::pow(apart(s.hands()[0].p[8], still.p[8]), 2), ++n;
    }
    raw = std::sqrt(raw / n), out = std::sqrt(out / n);
    std::printf("      (a fingertip at rest: %.2f mm rms, held steady %.2f)\n", raw * 1e3, out * 1e3);
    check("a hand at rest wanders much less", out < raw * 0.5);
    check("...and goes by its side", s.hands().size() == 1 && s.hands()[0].id == 1 && s.hands()[0].right);

    double worst = 0;
    int64_t ns = 20'000 * kMs;
    for (int i = 0; i < 120; ++i) {   // a metre a second
        ns += 17 * kMs;
        const handcut::Hand h = hand(float(i) * 0.017f, 1, 0, ns);
        s.Tick({noisy(h)});
        if (i > 30) worst = std::max(worst, apart(s.hands()[0].p[8], h.p[8]));
    }
    check("a moving one is hardly behind", worst < 0.012);
    check("...and its speed is known", std::fabs(s.hands()[0].v[0] - 1) < 0.25);

    s.Tick({hand(0, 1, 0, ns += 1000 * kMs)});
    handcut::Hand off = hand(0, 1, 0, ns += 17 * kMs);
    off.p[8][1] += 0.06f;
    s.Tick({off});
    const double jumped = apart(s.hands()[0].p[8], hand(0, 1, 0, 0).p[8]);
    s.Tick({hand(0, 1, 0, ns += 17 * kMs)});
    check("a fingertip seen 6 cm off once stays where it was", jumped < 0.001 && apart(s.hands()[0].p[8], hand(0, 1, 0, 0).p[8]) < 0.001);
    s.Tick({hand(0.2f, 1, 0, ns += 17 * kMs)});
    s.Tick({hand(0.2f, 1, 0, ns += 17 * kMs)});
    check("...seen twice, it's there, and not flung there", apart(s.hands()[0].p[8], hand(0.2f, 1, 0, 0).p[8]) < 0.001 && s.hands()[0].speed() < 0.01);
    const handcut::Hand again = s.hands()[0];
    s.Tick({hand(0.2f, 1, 0, ns)});
    check("the same sighting again changes nothing", !std::memcmp(again.p, s.hands()[0].p, sizeof again.p));
    s.Tick({});
    check("none seen, none", s.hands().empty());
}

static void pinched() {
    const bool no[2] = {};
    pinching::Pinching p;
    handcut::Gesture left, g;
    int64_t ns = 0;
    auto tick = [&](float gap, bool down, const bool typing[2], bool seen = true, bool lost = false) {
        ns += 17 * kMs;
        g.tracked = seen, g.down = down, g.lost = lost;
        std::vector<handcut::Hand> hands;
        if (seen) hands.push_back(hand(0, 1, 0, ns, gap));
        p.Tick(left, g, hands, typing, ns);
        return p.pinches().size() == 1 && p.pinches()[0].down;
    };
    check("an open hand doesn't pinch", !tick(0.08f, false, no) && p.pinches().size() == 1 && p.pinches()[0].hand == 2);
    check("it pinches when ft-hands says so", tick(0.015f, true, no) && tick(0.01f, true, no));
    check("...through a shake", tick(0.03f, true, no) && tick(0.012f, true, no));
    check("...parted fast, it's over, whatever ft-hands says", !tick(0.06f, true, no));
    check("...and doesn't begin again by itself", !tick(0.03f, true, no) && !tick(0.03f, true, no));
    check("...till the fingers meet", tick(0.012f, true, no));
    check("ft-hands says it's over: it is", !tick(0.02f, false, no));
    tick(0.012f, true, no);
    check("a fist taking over holds on", tick(0.012f, false, no, true, true) && tick(0.012f, false, no, true, true));
    bool holds = true;
    for (int i = 0; i < 20; ++i) holds = holds && tick(0, false, no, false, true);
    check("out of sight, it holds on", holds);
    check("...and is found still holding", tick(0.012f, true, no));
    for (int i = 0; i < 40; ++i) holds = tick(0, false, no, false, true);
    check("...but not for long", !holds && p.pinches().empty());
    const bool typing[2] = {false, true};
    check("a hand on the keyboard pinches nothing", !tick(0.012f, true, typing) && p.pinches().empty());
    check("...nor when it's just done", !tick(0.03f, true, no) && !tick(0.03f, false, no) && tick(0.012f, true, no));
}

static void fronted() {
    world::Draw d;
    d.world = math34::YawAt(0.3, 2, 0, 1.4, -0.5);
    for (int k = 0; k < 3; ++k) d.lo[k] = -0.05f, d.hi[k] = 0.05f;   // 20 cm, as it stands
    const float eyes[2][3] = {{-0.03f, 1.6f, 0}, {0.03f, 1.6f, 0}};
    auto before = [&](float x, float z) { return front::Before({hand(x, 1.2f, z, 0)}, {d}, eyes).size() == 1; };
    check("a thing between a hand and the eyes may be over it", before(0, -0.8f));
    check("...not one behind it", !before(0, -0.25f));
    check("...nor one beside it", !before(0.5f, -0.8f));
    check("no hands, nothing over them", front::Before({}, {d}, eyes).empty());

    front::Hands h;
    h.Tick({hand(0, 1, 0, 0)});
    const uint64_t was = h.version();
    check("a hand has a shape", !h.triangles().empty() && h.triangles().size() % 9 == 0);
    h.Tick({hand(0.0004f, 1, 0, 0)});
    check("...the same while it's still", h.version() == was);
    h.Tick({hand(0.002f, 1, 0, 0)});
    check("...and another as it moves", h.version() != was);
    h.Tick({});
    check("...and none once it's gone", h.triangles().empty());
}

int main() {
    held();
    pinched();
    fronted();
    std::printf("%s\n", failed ? "FAILED" : "all ok");
    return failed ? 1 : 0;
}
