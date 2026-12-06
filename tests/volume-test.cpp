// The CPU side of ft-space (space/): where a volume stands and the matrices that stand it there,
// the sheet it is drawn on and what each eye sees through it, when a still head needs no new
// picture (volume.h), and the commands on its socket (commands.h). No GPU, OpenVR or headset.
#include "../commands.h"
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

// A box 0.4 m wide, 1 m tall and 0.2 m deep standing on the floor over the origin, every vertex on the hips.
static bodyfile::Body box() {
    bodyfile::Body b;
    b.unit = 1e-3f;
    b.present[bodyfile::kHips] = true;
    for (int i = 0; i < 8; ++i) {
        const double x = i & 1 ? 0.2 : -0.2, y = i & 2 ? 1.0 : 0.0, z = i & 4 ? 0.1 : -0.1;
        for (const double c : {x, y, z}) b.pos.push_back(int16_t(std::lround(c / b.unit)));
        for (int k = 0; k < 3; ++k) b.nrm.push_back(0);
        b.uv.push_back(0), b.uv.push_back(0);
        for (int k = 0; k < 4; ++k) b.bones.push_back(uint8_t(bodyfile::kHips)), b.weights.push_back(uint8_t(k ? 0 : 255));
    }
    for (const uint16_t i : {0, 1, 3, 0, 3, 2}) b.idx.push_back(i);
    return b;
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
    const std::vector<billboard::Ball> rest = billboard::Balls(box());
    check("the box is within one ball, on the hips", rest.size() == 1 && rest[0].role == bodyfile::kHips && rest[0].radius > 0.5);
    volume::Place p;
    p.at = {0, 0, -2};
    const Vec eyes[2] = {{-0.032, 1.6, 0}, {0.032, 1.6, 0}};
    volume::View v;
    check("seen from 2 m", volume::Seen(rest, p, eyes, v) && v.sees[0] && v.sees[1]);
    check("its sheet faces the eyes, upright", near(v.sheet.glass.out, {0, 0, 1}) && near(v.sheet.glass.up, {0, 1, 0}));
    check("...through the box's middle", std::fabs(v.sheet.glass.centre.z + 2) < 1e-6);
    check("...wide enough to hold it", v.sheet.glass.width >= 2 * rest[0].radius && v.sheet.glass.width == v.sheet.glass.height);
    // every corner of the box lands on the sheet for both eyes
    float m[bodyfile::kRoles][12];
    volume::Bones(p, m);
    bool inside = true;
    for (int i = 0; i < 8; ++i) {
        const Vec corner = moved(m[0], {i & 1 ? 0.2 : -0.2, i & 2 ? 1.0 : 0.0, i & 4 ? 0.1 : -0.1});
        for (int e = 0; e < 2; ++e) {
            const Vec c = viewmath::Project(v.clip[e], corner);
            inside = inside && std::fabs(c.x) <= 1 && std::fabs(c.y) <= 1 && std::fabs(c.z) <= 1;
        }
    }
    check("every corner is in both eyes' views", inside);

    volume::Place big = p;
    big.scale = 2;
    volume::View bigger;
    check("twice the size, a sheet twice as wide or so", volume::Seen(rest, big, eyes, bigger) && bigger.sheet.glass.width > 1.8 * v.sheet.glass.width - 0.2);

    const Vec inside_eyes[2] = {{-0.032, 0.5, -2}, {0.032, 0.5, -2}};
    volume::View none;
    check("eyes inside it see nothing to draw", !volume::Seen(rest, p, inside_eyes, none));
    check("no model, nothing to draw", !volume::Seen({}, p, eyes, none));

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
}

int main() {
    places();
    sheets();
    commands();
    std::printf(failed ? "%d FAILED\n" : "all ok\n", failed);
    return failed != 0;
}
