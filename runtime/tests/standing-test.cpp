// Where framespace's sheet stands, and when it moves (runtime/standing.h): not while the head turns
// and sways and things move a little, so that a picture changes nothing else; and where it
// doesn't do any more, it's stood afresh, seldom. No GPU.
#include "../standing.h"

#include <cmath>
#include <cstdio>
#include <random>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

static sheetplan::Head head(double x, double y, double z, double yawDegrees, double pitchDegrees = 0) {
    const double a = yawDegrees * M_PI / 180, p = pitchDegrees * M_PI / 180;
    sheetplan::Head h = sheetplan::HeadAt({x, y, z}, {-std::sin(a), 0, -std::cos(a)});
    sheetplan::Pose tilt;
    tilt.m[1][1] = tilt.m[2][2] = float(std::cos(p)), tilt.m[1][2] = float(-std::sin(p)), tilt.m[2][1] = float(std::sin(p));
    h.pose = sheetplan::Mul(h.pose, tilt);
    return h;
}

// A box `size` metres wide round (x, y, z).
static world::Draw box(double x, double y, double z, float size) {
    world::Draw d;
    d.world = math34::YawAt(0, 1, x, y, z);
    for (int k = 0; k < 3; ++k) d.lo[k] = -size / 2, d.hi[k] = size / 2;
    return d;
}

// Whether a sheet shows every corner of what an eye sees.
static bool shows(const standing::Standing &s, const sheetplan::Head &h, const std::vector<world::Draw> &draws) {
    const standing::Need n = standing::Needed(s.plan(), h, draws);
    const double hw = s.plan().width / 2 + 1e-6, hh = s.plan().height / 2 + 1e-6;
    return n.fits && (!n.rect.some() || (n.rect.x0 >= -hw && n.rect.x1 <= hw && n.rect.y0 >= -hh && n.rect.y1 <= hh));
}

int main() {
    {
        standing::Standing s(true);
        auto h = head(0,1.6,0,0);
        h.sharp = 2400;
        const std::vector<world::Draw> content{box(0,1.6,-1,.8f)};
        check("large sheet", s.Stand(h,content,2560,1) && std::max(s.px().w,s.px().h) == 2560);
        const auto p = s.plan();
        check("temporary cap", s.Stand(h,content,2048,2) && std::max(s.px().w,s.px().h) == 2048);
        check("retry restores the grid on the original plane", s.Stand(h,content,2560,3) &&
              std::max(s.px().w,s.px().h) == 2560 && (s.plan().centre-p.centre).norm() == 0 &&
              s.plan().width == p.width && s.plan().height == p.height && s.planes() == 1);
    }
    const std::vector<world::Draw> volume = {box(0, 1.3, -0.8, 0.4f)};
    {
        standing::Standing s;
        check("nothing in sight, no sheet", !s.Stand(head(0, 1.6, 0, 180), volume, 2048, 0) && s.times() == 0);
        check("something, one", s.Stand(head(0, 1.6, 0, 0), volume, 2048, 1) && s.times() == 1 && s.px().w > 0);
        const avatar::Vec at = s.plan().centre;
        bool all = true;
        for (int i = 0; i < 2000; ++i) {   // looking about and swaying
            const double t = i / 90.0;
            const sheetplan::Head h = head(0.04 * std::sin(t), 1.6 + 0.02 * std::sin(2.1 * t), 0.04 * std::sin(0.7 * t), 25 * std::sin(0.9 * t), 20 * std::sin(1.3 * t));
            all = all && s.Stand(h, volume, 2048, 2 + t) && shows(s, h, volume);
        }
        check("it stays while the head turns and sways", s.times() == 1 && (s.plan().centre - at).norm() == 0);
        check("...with all that's seen on it", all);
        check("out of sight and back, it stays", !s.Stand(head(0, 1.6, 0, 180), volume, 2048, 30) && s.Stand(head(0, 1.6, 0, 0), volume, 2048, 31) && s.times() == 1);
        check("a step nearer, and it's stood afresh", s.Stand(head(0, 1.5, -0.45, 0), volume, 2048, 40) && s.times() == 2 && shows(s, head(0, 1.5, -0.45, 0), volume));
        check("...and round it", s.Stand(head(0.5, 1.5, -0.6, 60), volume, 2048, 50) && s.times() == 3);
    }
    {
        standing::Standing s;
        s.Stand(head(0, 1.6, 0, 0), volume, 2048, 0);
        bool all = true;
        for (int i = 0; i < 900; ++i) {   // something that comes out of it and goes back
            std::vector<world::Draw> draws = volume;
            draws.push_back(box(0.6 * std::sin(i / 60.0), 1.3, -0.8, 0.1f));
            all = all && s.Stand(head(0, 1.6, 0, 0), draws, 2048, 1 + i / 90.0) && shows(s, head(0, 1.6, 0, 0), draws);
        }
        check("what moves about in front of you outgrows it a few times at most", all && s.times() <= 5);
        std::printf("      (%d)\n", s.times());
    }
    {
        // a room's worth all round: walking about in it
        standing::Standing s;
        const std::vector<world::Draw> room = {box(0, 1.5, 0, 12), box(0, 1.3, -0.8, 0.4f)};
        bool all = true;
        for (int i = 0; i < 900; ++i) {
            const double t = i / 90.0;
            const sheetplan::Head h = head(0.3 * std::sin(t), 1.6, 0.3 * std::sin(0.8 * t), 10 * std::sin(t));
            all = all && s.Stand(h, room, 2048, t) && shows(s, h, room);
        }
        check("an immersive space all round, it's stood some few times", all && s.times() <= 25);
        std::printf("      (%d)\n", s.times());
    }
    {
        standing::Standing s;
        std::vector<world::Draw> draws = {box(0, 1.3, -1, 1.2f), box(0, 1.6, -1, 0.1f)};
        s.Stand(head(0, 1.6, 0, 0), draws, 2048, 0);
        draws.erase(draws.begin());
        const double wide = s.plan().width;
        s.Stand(head(0, 1.6, 0, 0), draws, 2048, 1), s.Stand(head(0, 1.6, 0, 0), draws, 2048, 3);
        check("much too big for a moment, it stays", s.plan().width == wide);
        s.Stand(head(0, 1.6, 0, 0), draws, 2048, 5);
        check("...and for long, it's made smaller", s.plan().width < wide);
    }
    {
        // a window beside a table, nearly all that's seen of it past the edge of sight: looking from one to the other
        standing::Standing s;
        const std::vector<world::Draw> two = {box(0, 0.9, -0.9, 0.5f), box(1.2, 1.7, -0.6, 0.3f)};
        bool all = true;
        for (int i = 0; i < 1800; ++i) {
            const double t = i / 90.0;
            const sheetplan::Head h = head(0.05 * std::sin(t), 1.6, 0.05 * std::sin(0.8 * t), -30 + 35 * std::sin(0.9 * t), -25 + 15 * std::sin(1.3 * t));
            all = all && s.Stand(h, two, 2048, t) && shows(s, h, two);
        }
        std::printf("      (%d, %d planes)\n", s.times(), s.planes());
        check("more than the eyes see at once, it doesn't move as the head turns", all && s.times() <= 3 && s.planes() == 1);
    }
    {
        // what outgrows it makes it bigger where it is: nothing that's seen moves
        standing::Standing s;
        std::vector<world::Draw> draws = {box(0, 1.6, -1.2, 0.2f)};
        const sheetplan::Head h = head(0, 1.6, 0, 0);
        s.Stand(h, draws, 2048, 0);
        const sheetplan::Plan was = s.plan();
        draws.push_back(box(0.9, 1.4, -0.9, 0.2f));
        s.Stand(h, draws, 2048, 1);
        check("outgrown, it's bigger in the same plane", s.times() == 2 && s.planes() == 1 && shows(s, h, draws) && std::fabs((s.plan().centre - was.centre).dot(was.out)) < 1e-9 &&
                                                             (s.plan().out - was.out).norm() < 1e-9);
    }
    {
        // something just past the edge of sight makes it big, and would again
        standing::Standing s;
        const std::vector<world::Draw> apart = {box(0, 1.6, -1, 0.1f), box(1.3, 1.6, -0.95, 0.1f)};
        for (int i = 0; i < 40; ++i) s.Stand(head(0, 1.6, 0, 0), apart, 2048, i);
        check("as big again if it were stood afresh, it stays", s.plan().width > 1 && s.times() == 1);
    }
    {
        const auto h = head(0, 1.6, 0, 0);
        const screenfit::Screen screen{{0, 1.6, -1}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 1, 0.6};
        const auto far = box(0, 1.6, -2, 0.4f);
        const auto near = box(0, 1.6, -0.6, 0.05f);
        standing::Standing s;
        s.Stand(h, {far}, 2048, 0, {screen});
        check("content behind the screen stays there", s.plan().centre.z < -1);
        check("a foreground box outside the screen leaves the plane alone",
              screenfit::Slide(s.plan(), h, {box(0.5, 1.6, -0.6, 0.05f)}, {screen}) == 0);
        const std::vector<world::Draw> both{near, far};
        s.Stand(h, both, 2048, 0.01, {screen});
        check("a block entering the screen moves the sheet ahead on the first draw",
              s.plan().centre.z > -1 && s.times() == 2 && shows(s, h, both));
        for (int i = 0; i < 100; ++i) s.Stand(h, both, 2048, 0.02 + i * 0.01, {screen});
        check("the sheet then stays still", s.times() == 2);
        standing::Standing first;
        first.Stand(h, both, 2048, 0, {screen});
        check("also in front on opening", first.plan().centre.z > -1 && shows(first, h, both));
        auto close = screen;
        close.centre.z = -0.4;
        const std::vector<world::Draw> closeUp{box(0, 1.6, -0.3, 0.05f)};
        standing::Standing limited;
        for (int i = 0; i < 40; ++i) limited.Stand(head(0, 1.6, i * 0.001, 0), closeUp, 2048, i * 0.01, {close});
        check("at the near limit, a small step back doesn't keep moving the plane", limited.times() == 1);
        auto slant = screen;
        slant.centre.z = -1.1;
        slant.out = {0.6, 0, 0.8}, slant.right = {0.8, 0, -0.6};
        sheetplan::Plan flat = s.plan();
        flat.centre = {0, 1.6, -1}, flat.out = {0, 0, 1};
        check("only the near edge of a slanted screen crosses the sheet",
              screenfit::Slide(flat, h, {box(-0.18, 1.6, -0.6, 0.05f)}, {slant}) > 0 &&
              screenfit::Slide(flat, h, {box(0.12, 1.6, -0.6, 0.05f)}, {slant}) == 0);
    }
    std::printf("%s\n", failed ? "FAILED" : "all ok");
    return failed ? 1 : 0;
}
