#include "../standing.h"
#include <cmath>
#include <cstdio>
#include <vector>
#include <algorithm>
#include <cassert>

static world::Draw make(double x, double y, double z, double w, double h, double depth, double yaw) {
    world::Draw d;
    d.world = math34::YawAt(yaw, 1, x, y, z);
    d.hi[0] = w/2, d.hi[1] = h/2, d.hi[2] = depth/2;
    for (int i = 0; i < 3; ++i) d.lo[i] = -d.hi[i];
    return d;
}

// A foreground panel brings the sheet close. Walking up to the panel
// must leave the outgoing sheet usable until the spare takes over.
static void approach() {
    const screenfit::Screen screen{{0, 1.6, -.4}, {1,0,0}, {0,1,0}, {0,0,1}, 1, .6};
    const std::vector<world::Draw> scene{make(0,1.6,-.3,.05,.05,.01,0), make(0,1.6,-1.6,.8,.40,.03,0)};
    for (bool fitted : {false, true}) {
        standing::Standing s(fitted);
        auto head = sheetplan::HeadAt({0,1.6,0}, {0,0,-1});
        assert(s.Stand(head, scene, 2048, 0, {screen}));
        auto first = s.plan();
        assert(std::abs(first.away - screenfit::kFloor) < .001);
        for (int i = 1; i <= 15; ++i) {
            head.pose.m[2][3] = -.01f * i;
            assert(s.Stand(head, scene, 2048, i / 90., {screen}));
            if (i <= 10) assert(s.times() == 1);
            if (s.times() > 1) {
                const double old = (sheetplan::Look(head).between - first.centre).dot(first.out);
                // At 0.9 m/s there is still 25 cm at the end of a 60 ms handoff.
                assert(old - .9 * .060 > .25);
                assert(s.plan().away >= screenfit::kFloor - 1e-6);
                const auto need = standing::Needed(s.plan(), head, scene);
                assert(need.fits && standing::Within(need.rect, s.plan()));
                break;
            }
        }
        assert(s.times() == (fitted ? 2 : 1));
        const auto before = s.times();
        for (int i = 0; i < 100; ++i) {
            head.pose.m[2][3] += .0001f;
            assert(s.Stand(head, scene, 2048, .2 + i / 90., {screen}));
        }
        assert(s.times() == before);
    }
}

// Walk past a small foreground control. Once it is behind us, its rapid
// growth must not cost the distant panel detail on a fresh plane.
static void pastPanel() {
    const screenfit::Screen screen{{0, 1.6, -.7}, {1,0,0}, {0,1,0}, {0,0,1}, 1, .6};
    const std::vector<world::Draw> scene{make(0,1.6,-.3,.05,.05,.01,0), make(0,1.6,-1.6,2.,.40,.03,0)};
    standing::Standing control(true, false), fitted(true);
    for (int i = 0; i <= 50; ++i) {
        auto h = sheetplan::HeadAt({0,1.6,-.01*i}, {0,0,-1});
        h.sharp = 1203;
        for (auto *s : {&control, &fitted}) assert(s->Stand(h, scene, 2048, i/90., {screen}));
        const auto need = standing::Needed(fitted.plan(), h, scene);
        assert(need.fits && standing::Within(need.rect, fitted.plan()));
    }
    assert(control.planes() >= 3 && control.times() == fitted.times());
    assert(fitted.px().w / fitted.plan().width >= 1.15 * control.px().w / control.plan().width);
}

// A desktop in the other direction must not pull a floor scene up to the
// viewer. A conflict near either lens edge still needs the clearance.
static void screenEdge() {
    const screenfit::Screen screen{{0,1.6,-1}, {1,0,0}, {0,1,0}, {0,0,1}, 2, 1};
    const auto front = sheetplan::HeadAt({0,1.6,0}, {0,0,-1});
    const auto back = sheetplan::HeadAt({0,1.6,0}, {0,0,1});
    const auto p = sheetplan::Place(front, {make(0,1.6,-2,.4,.4,0,0)});
    const std::vector<world::Draw> near{make(.2,1.6,-.6,.02,.02,0,0)};
    assert(screenfit::Slide(p, back, near, {screen}) > 0);
    assert(screenfit::Slide(p, back, near, {screen}, true) == 0);
    auto h = front;
    for (int e : {0,1}) h.raw[e][1] = .1f;
    assert(screenfit::Slide(p, h, near, {screen}, true) == 0);
    for (int e : {0,1}) {
        h.raw[e][1] = .4f;
        assert(screenfit::Slide(p, h, near, {screen}, true) > 0);
        h.raw[e][1] = .1f;
    }
}

// The image stays inside the original aperture even when the viewer
// comes much closer. Restore the sampling density before it halves.
static void longApproach() {
    standing::Standing s(true);
    const std::vector<world::Draw> scene{make(0,1.6,-2,.15,.15,0,0)};
    auto h = sheetplan::HeadAt({0,1.6,0}, {0,0,-1});
    assert(s.Stand(h, scene, 2048, 0));
    h.pose.m[2][3] = -.5;
    assert(s.Stand(h, scene, 2048, 1) && s.times() == 1);
    h.pose.m[2][3] = -.7;
    assert(s.Stand(h, scene, 2048, 1.5) && s.times() == 2);
    assert(s.px().w * s.plan().away / s.plan().width >= h.sharp - 1);
}

static void twoPanels() {
    standing::Standing s(true);
    auto h = sheetplan::HeadAt({0,1.6,0}, {0,0,-1});
    h.sharp = 1203;
    std::vector<world::Draw> scene{make(0,1.6,-1,2,.4,0,0)};
    assert(s.Stand(h, scene, 2048, 0));
    scene.push_back(make(2.3,1.6,-1,.4,.4,0,0));
    h = sheetplan::HeadAt({0,1.6,0}, {sin(.3),0,-cos(.3)});
    h.sharp = 1203;
    const auto need = standing::Needed(s.plan(), h, scene);
    const auto stretched = standing::Along(s.plan(), need, h, scene, .4, standing::kLeast);
    assert(stretched.any);
    for (int i = 1; i <= 90; ++i) {
        assert(s.Stand(h, scene, 2048, i / 90.));
        const auto visible = standing::Needed(s.plan(), h, scene);
        assert(visible.fits && standing::Within(visible.rect, s.plan()));
        assert(s.times() == 2);
    }
    assert(s.px().w * s.plan().away / s.plan().width >= 1.15 * 2048 * stretched.away / stretched.width);
}

// A window opens a floor scene. The old window plane wastes pixels on
// empty space below the viewer. Compare with opening both scenes together.
static void openFloor() {
    auto h = sheetplan::HeadAt({0,1.6,0}, {0,0,-1});
    h.sharp = 1203;
    for (int cap : {2048, 2560}) {
        standing::Standing opened(true), together(true);
        std::vector<world::Draw> scene{make(0,1.5,-.6,.52,.35,.01,0)};
        assert(opened.Stand(h, scene, cap, 0, {}, 1));
        scene.push_back(make(0,.08,-1.78,2.45,.16,1.87,0));
        scene.push_back(make(0,1.17,-.43,.28,.18,.1,0));
        assert(together.Stand(h, scene, cap, 1, {}, 2));
        assert(opened.Stand(h, scene, cap, 1, {}, 2));
        const auto density = [](const auto &s) { return s.px().w * s.plan().away / s.plan().width; };
        assert(density(opened) >= .99 * density(together));
        assert(standing::Stable(opened.plan(), h, scene, .35f));
        const int planes = opened.planes();
        for (int i=0; i<40; ++i) {
            const auto down = sheetplan::HeadAt({0,1.6,0}, {0,-sin(i*.018),-cos(i*.018)});
            assert(opened.Stand(down, scene, cap, 1.1+i*.01, {}, 2));
            const auto visible = standing::Needed(opened.plan(), down, scene);
            assert(visible.fits && standing::Within(visible.rect, opened.plan()));
        }
        assert(opened.planes() == planes);
    }
}

int main() {
    openFloor();
    screenEdge();
    twoPanels();
    longApproach();
    approach();
    pastPanel();

    auto h = sheetplan::HeadAt({0,1.6,0}, {0,0,-1}, .064, 1.7);
    h.sharp = 1203;
    for (int burst : {1, 2, 3}) {
        standing::Standing s(true);
        const auto place = [&](double t, double w) {
            assert(s.Stand(h, {make(0,1.6,-1,w,w,0,0)}, 2048, t));
        };
        place(0, .25);
        place(.25, burst == 3 ? 1.50 : 1.6);
        if (burst >= 2) place(.5, burst == 3 ? 2.70 : 3.23);
        if (burst == 3) { h = sheetplan::HeadAt({0,1.6,0}, {0,0,-1}, .064, 2.8); h.sharp = 1203; place(.75, 5.4); }
        const int start = s.times();
        const double at = .25 * burst + 6;
        const double w = burst == 1 ? 1.6 : burst == 3 ? 2.70 : 3.04;
        place(at - .01, w);
        printf("burst %d stood %d width %.2f wake %.2f\n", burst, start, s.plan().width, s.wake());
        assert(s.times() == burst + 1 && s.wake() == at);
        const double area = s.plan().width * s.plan().height;
        place(at, w);
        assert(s.recoveries() == (burst > 1));
        if (burst > 1) assert(s.plan().width * s.plan().height <= area * .5);
        place(30, w);
        assert(s.times() == start + (burst > 1));
    }
    for (int scene = 0; scene < 3; ++scene) {
        std::vector<world::Draw> draws = {make(0,1.3,-1,.32,.32,.32,0), make(0,1,-.6,.24,.192,0,0)};
        if (scene >= 1) draws.push_back(make(.46,1.5,-.38,.46,.34,0,-.88));
        if (scene >= 2) draws.push_back(make(.35,.95,-.37,.75,.06,.45,-.88));
        int arms[3] = {};
        standing::Standing stable(true), reference(true, false);
        for (int i = 0; i < 900; ++i) {
            double t = i/90., yaw = .6*sin(t*1.4);
            auto head = sheetplan::HeadAt({.055*sin(t),1.6+.03*cos(1.3*t),.04*sin(t*.5)}, {-sin(yaw),0,-cos(yaw)});
            head.sharp = 1203;
            standing::Standing a, b(true);
            if (!a.Stand(head, draws, 2048, t)) continue;
            assert(b.Stand(head, draws, 2048, t));
            ++arms[b.arm()];
            if (b.arm()) {
                const auto n = standing::Needed(b.plan(), head, draws);
                assert(n.fits && standing::Within(n.rect, b.plan()));
                assert(b.px().w / b.plan().width >= 1.15 * a.px().w / a.plan().width - 1e-6);
            }
            reference.Stand(head, draws, 2048, t);
            stable.Stand(head, draws, 2048, t);
            if (stable.arm()) {
                const auto n = standing::Needed(stable.plan(), head, draws);
                assert(n.fits && standing::Within(n.rect, stable.plan()));
            }
        }
        printf("scene %d broad %d margin %d narrow %d refits %d -> %d\n", scene, arms[0], arms[1], arms[2], reference.times(), stable.times());
        assert(stable.times() - 1 - stable.recoveries() <= (reference.times() - 1 - reference.recoveries()) * 1.1);
        if (scene == 1) assert(arms[1] + arms[2] > 450);
    }
    standing::Standing trial(true);
    std::vector<world::Draw> wide{make(0,1.6,-1,4,3,0,0)};
    assert(trial.Stand(h, wide, 2560, 0));
    const auto first = trial.plan();
    standing::Standing control(true);
    assert(control.Stand(h, wide, 2048, 0));
    assert(control.plan().width == first.width && control.plan().height == first.height);
    assert(trial.px().w == 2560 && trial.Stand(h, wide, 2048, 1));
    assert(trial.px().w == 2048 && first.width == trial.plan().width);
    assert((first.centre - trial.plan().centre).norm() == 0);
}
