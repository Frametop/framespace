// The CPU side of framespace (runtime/): where a volume stands and the matrices that stand it there,
// when a still head needs no new picture (volume.h), the sheet the shared pass is drawn on and
// what each eye sees through it (sheetplan.h), and the commands on its socket (commands.h). No GPU, OpenVR or headset.
#include "../commands.h"
#include "../../lib/draw/mirror.h"
#include "../sheetplan.h"
#include "../volume.h"

#include <cmath>
#include <cstdio>
#include <string>

using avatar::Vec;

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

static bool near(const Vec &a, const Vec &b, double eps = 1e-5) { return (a - b).norm() < eps; }

// A point of a model at rest (metres), where the bones put it.
static Vec moved(const float m[12], const Vec &p) {
    return {m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7], m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]};
}

static void places() {
    float m[bodyfile::kRoles][12];
    volume::Place p;
    p.at = {1, 0, -2}, p.yaw = M_PI / 2, p.scale = 2;
    volume::Bones(p, m);
    check("its origin stands where it was put", near(moved(m[bodyfile::kHips], {0, 0, 0}), {1, 0, -2}));
    check("it is scaled up", near(moved(m[bodyfile::kHips], {0, 1, 0}), {1, 2, -2}));
    check("a quarter turn to the left has its front (-z) face -x", near(moved(m[bodyfile::kHips], {0, 0, -1}), {-1, 0, -2}));
    bool same = true;
    for (int r = 0; r < bodyfile::kRoles; ++r)
        for (int i = 0; i < 12; ++i) same = same && m[r][i] == m[bodyfile::kHips][i];
    check("every bone moves it the same: it is rigid", same);

    const double toEast = volume::Facing({0, 0, 0}, {3, 1.6, 0});
    volume::Place facing;
    facing.yaw = toEast;
    volume::Bones(facing, m);
    check("it is turned to face a viewer to its right", near(moved(m[0], {0, 0, -1}), {1, 0, 0}));
    check("a viewer straight over it leaves it facing -z", volume::Facing({1, 0, 1}, {1, 3, 1}) == 0);

    const volume::Place ahead = volume::Ahead({2, 1.6, 2}, {0, -0.5, -1}, 0, 1.5);
    check("in front of you: kAhead ahead, level, on the floor", near(ahead.at, {2, 0, 2 - volume::kAhead}));
    check("...turned half round to face you, its own size kept as asked", std::fabs(std::fabs(ahead.yaw) - M_PI) < 1e-9 && ahead.scale == 1.5);
    check("looking straight down puts it ahead along -z", near(volume::Ahead({0, 1.6, 0}, {0, -1, 0}, 0).at, {0, 0, -volume::kAhead}));

    check("a place in reach is valid", volume::Valid(ahead));
    volume::Place bad = ahead;
    bad.at.x = 25;
    check("one past kReach isn't", !volume::Valid(bad));
    bad = ahead, bad.at.y = NAN;
    check("nor one that isn't a number", !volume::Valid(bad));
    bad = ahead, bad.scale = 0.01;
    check("nor a scale too small", !volume::Valid(bad));
    bad = ahead, bad.scale = 11;
    check("nor one too large", !volume::Valid(bad));
    bad = ahead, bad.yaw = INFINITY;
    check("nor a turn that isn't a number", !volume::Valid(bad));
}

static void sheets() {
    // a box 0.4 m wide, 1 m tall and 0.2 m deep on the floor 2 m ahead, and a head 1.6 m up looking at it
    world::Draw d;
    d.world = math34::YawAt(0, 1, 0, 0, -2);
    const float lo[3] = {-0.2f, 0, -0.1f}, hi[3] = {0.2f, 1, 0.1f};
    for (int i = 0; i < 3; ++i) d.lo[i] = lo[i], d.hi[i] = hi[i];
    sheetplan::Head h;
    h.pose.m[1][3] = 1.6f;
    for (int e = 0; e < 2; ++e) {
        h.eyeToHead[e].m[0][3] = e ? 0.032f : -0.032f;
        const float raw[4] = {-1.66f, 1.21f, -1.74f, 1.16f};   // the Frame's left lens
        for (int i = 0; i < 4; ++i) h.raw[e][i] = raw[i];
    }
    const sheetplan::Plan p = sheetplan::Place(h, {d});
    check("a sheet for the box", p.any);
    check("it faces the eyes, upright", near(p.out, {0, 0, 1}) && near(p.up, {0, 1, 0}));
    check("...through the box's middle", std::fabs(p.centre.z + 2) < 1e-6);
    // every corner of the box lands on the sheet for both eyes
    mirror::Glass g;
    g.centre = p.centre, g.right = p.right, g.up = p.up, g.out = p.out, g.width = p.width, g.height = p.height;
    bool inside = true;
    for (int e = 0; e < 2; ++e) {
        viewmath::Mat4 clip;
        const sheetplan::Pose at = sheetplan::EyePose(h, e);
        inside = inside && mirror::Window(g, {at.m[0][3], at.m[1][3], at.m[2][3]}, sheetplan::kNear, sheetplan::kFar, clip);
        for (int i = 0; i < 8; ++i) {
            const Vec c = viewmath::Project(clip, {i & 1 ? 0.2 : -0.2, i & 2 ? 1.0 : 0.0, -2 + (i & 4 ? 0.1 : -0.1)});
            inside = inside && std::fabs(c.x) <= 1 && std::fabs(c.y) <= 1 && std::fabs(c.z) <= 1;
        }
    }
    check("every corner is in both eyes' views", inside);
    check("...and the sheet isn't much bigger than it", p.width < 0.6 && p.height < 1.4);

    world::Draw big = d;
    big.world = math34::YawAt(0, 2, 0, 0, -2);
    check("twice the size, a sheet twice as big or so", sheetplan::Place(h, {big}).width > 1.8 * p.width - 0.1);

    world::Draw wide = d;
    wide.world = math34::YawAt(0, 40, 0, -30, -2);
    const sheetplan::Plan clamped = sheetplan::Place(h, {wide});
    check("one too big for the eyes, a sheet only as big as they see", clamped.any && clamped.height < (1.74 + 1.16) * 2 * sheetplan::kMargin + 0.2);

    world::Draw behind = d;
    behind.world = math34::YawAt(0, 1, 0, 0, 3);
    check("one behind the head is no sheet", !sheetplan::Place(h, {behind}).any);
    const sheetplan::Plan both = sheetplan::Place(h, {d, behind});
    check("...and makes none bigger", both.any && std::fabs(both.width - p.width) < 1e-9 && std::fabs(both.height - p.height) < 1e-9);
    world::Draw beside = d;
    beside.world = math34::YawAt(0, 1, 30, 0, -2);
    check("...nor does one out of sight to the side", std::fabs(sheetplan::Place(h, {d, beside}).width - p.width) < 1e-9);
    world::Draw around = d;   // a room's worth, the head inside it
    around.world = math34::YawAt(0, 30, 0, -10, 0);
    const sheetplan::Plan in = sheetplan::Place(h, {around});
    // how far off it stands: among what's in sight, nearer the bigger things
    const auto ball = [&](double size, double z) {
        world::Draw b;
        b.world = math34::YawAt(0, 1, 0, 1.6f, float(z));
        for (int i = 0; i < 3; ++i) b.lo[i] = float(-size / 2), b.hi[i] = float(size / 2);
        return b;
    };
    const double block = sheetplan::Place(h, {ball(0.05, -0.5)}).away, table = sheetplan::Place(h, {ball(1, -2)}).away;
    const double mixed = sheetplan::Place(h, {ball(0.05, -0.5), ball(1, -2)}).away;
    check("a small thing near and a big one far, a sheet between, nearer the big one", block < mixed && mixed < table && mixed > (block + table) / 2);
    check("...and the other way about, nearer the near one", sheetplan::Place(h, {ball(0.5, -0.8), ball(0.05, -2)}).away < 1);
    check("one all round the head doesn't bring it nearer", std::fabs(sheetplan::Place(h, {ball(1, -2), around}).away - table) < 1e-6);
    check("a thing right at the eyes brings it no nearer than it may stand", sheetplan::Place(h, {ball(0.02, -0.1)}).away > sheetplan::kNearest - 1e-6);
    check("one all round the head, all the eyes see", in.any && in.width / in.away > 2.8 && in.width / in.away < 4.2);

    // how many pixels
    sheetplan::Plan fit = p;
    const sheetplan::Pixels px = sheetplan::Fit(fit, 900, 2048);
    check("a sheet's pixels are whole steps", px.w % sheetplan::kStep == 0 && px.h % sheetplan::kStep == 0 && px.w > 0 && px.h > px.w);
    check("...sharp, and square", std::fabs(px.w / fit.width - px.h / fit.height) < 1e-6 && std::fabs(px.w / fit.width * fit.away - 900) < 1e-6);
    check("...and it grows to take them", fit.width >= p.width && fit.height >= p.height);
    sheetplan::Plan whole = in;
    const sheetplan::Pixels most = sheetplan::Fit(whole, 900, 2048);
    check("as much as the eyes see takes as many as there are", std::max(most.w, most.h) == 2048 && most.w <= 2048 && most.h <= 2048);
    check("nothing, no sheet", !sheetplan::Place(h, {}).any);

    // a head 1.6 m up facing -z, then nudged, stepped and turned
    struct Head {
        double m[3][4];
    };
    const auto head = [](double x, double yawDegrees) {
        const double a = yawDegrees * M_PI / 180, c = std::cos(a), s = std::sin(a);
        return Head{{{c, 0, s, x}, {0, 1, 0, 1.6}, {-s, 0, c, 0}}};
    };
    const auto moved = [](const Head &a, const Head &b) { return volume::Moved(a.m, b.m); };
    check("a still head keeps the picture", !moved(head(0, 0), head(0, 0)));
    check("...and so does one that moved under kStill", !moved(head(0, 0), head(0.0003, 0)));
    check("one that stepped more needs a new one", moved(head(0, 0), head(0.001, 0)));
    check("...and so does one that turned half a degree (its eyes moved most of a millimetre)", moved(head(0, 0), head(0, 0.5)));
    check("...but not a tenth of one", !moved(head(0, 0), head(0, 0.1)));
}

static void commands() {
    using spacecmd::Command;
    using spacecmd::Parse;
    Command c = Parse("add chair /home/me/My Models/chair.ftmodel");
    check("add takes a name and the rest of the line as its path", c.kind == Command::kAdd && c.name == "chair" && c.path == "/home/me/My Models/chair.ftmodel");
    c = Parse("add\tchair   x.ftmodel");
    check("...with tabs and runs of spaces between", c.kind == Command::kAdd && c.name == "chair" && c.path == "x.ftmodel");
    check("add with no path is refused", Parse("add chair").kind == Command::kBad && Parse("add chair   ").kind == Command::kBad);
    check("a name that isn't one is refused", Parse("add Chair x").kind == Command::kBad && Parse("add ../x x").kind == Command::kBad);
    check("...and so is one too long", Parse("add " + std::string(40, 'a') + " x").kind == Command::kBad);

    c = Parse("move chair 1 0 -2.5");
    check("move takes where it stands, keeping its turn and size", c.kind == Command::kMove && near(c.at, {1, 0, -2.5}) && !c.hasYaw && !c.hasScale);
    c = Parse("move chair 1 0 -2 90 1.5");
    check("...or with a turn in degrees and a size", c.hasYaw && std::fabs(c.yaw - M_PI / 2) < 1e-9 && c.hasScale && c.scale == 1.5);
    check("move with too few numbers is refused", Parse("move chair 1 0").kind == Command::kBad);
    check("...or too many", Parse("move chair 1 0 0 0 1 9").kind == Command::kBad);
    check("...or one that isn't a number", Parse("move chair 1 x 0").kind == Command::kBad && Parse("move chair 1 0 0x").kind == Command::kBad);
    check("...or one that isn't finite", Parse("move chair nan 0 0").kind == Command::kBad && Parse("move chair 1 inf 0").kind == Command::kBad);

    check("front and remove take a name", Parse("front chair").kind == Command::kFront && Parse("remove chair").kind == Command::kRemove);
    check("...and nothing more", Parse("remove chair now").kind == Command::kBad && Parse("front").kind == Command::kBad);
    check("list, state and quit", Parse("list").kind == Command::kList && Parse("state").kind == Command::kState && Parse("quit").kind == Command::kQuit);
    check("...take nothing more", Parse("quit now").kind == Command::kBad);
    c = Parse("fly chair");
    check("an unknown command says so", c.kind == Command::kBad && c.why.find("fly") != std::string::npos);
    check("an empty line is refused", Parse("").kind == Command::kBad && Parse("   ").kind == Command::kBad);
    check("scenes and input take nothing", Parse("scenes").kind == Command::kScenes && Parse("input").kind == Command::kInput &&
                                            Parse("scenes all").kind == Command::kBad);
    c = Parse("point 3 0 1.4 0 0 0 -1 down");
    check("point: a ray, pressed", c.kind == Command::kPoint && c.id == 3 && c.down && !c.off && c.dir.z == -1 && c.at.y > 1.39);
    c = Parse("point 3 0 1.4 0 0 0 -1");
    check("...or not", c.kind == Command::kPoint && !c.down);
    c = Parse("point 3 off");
    check("...or gone", c.kind == Command::kPoint && c.off && c.id == 3);
    check("point refuses a ray with no way", Parse("point 3 0 1.4 0 0 0 0").kind == Command::kBad);
    check("...an id that isn't one", Parse("point -1 0 1 0 0 0 -1").kind == Command::kBad && Parse("point 9999999 off").kind == Command::kBad &&
                                         Parse("point x off").kind == Command::kBad);
    check("...a number too big or missing", Parse("point 1 5000 1 0 0 0 -1").kind == Command::kBad && Parse("point 1 0 1 0 0 0").kind == Command::kBad);
    check("...or a last word but down", Parse("point 1 0 1 0 0 0 -1 up").kind == Command::kBad);
    c = Parse("touch 2 0 1.4 -1");
    check("touch: a fingertip", c.kind == Command::kTouch && c.id == 2 && !c.off && c.at.z == -1);
    check("...or gone", Parse("touch 2 off").kind == Command::kTouch && Parse("touch 2 off").off);
    check("...and nothing more", Parse("touch 2 0 1 -1 down").kind == Command::kBad && Parse("touch 2 0 1").kind == Command::kBad);
}

int main() {
    places();
    sheets();
    commands();
    std::printf(failed ? "%d FAILED\n" : "all ok\n", failed);
    return failed != 0;
}
