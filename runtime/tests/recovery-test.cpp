// A distant label gets its pixels back after the other app leaves the view.
#include "../standing.h"
#include <cassert>
#include <cmath>

static world::Draw panel(double width) {
    world::Draw d{};
    d.world = math34::YawAt(0, 1, 0, 1.6, -1.5);
    d.hi[0] = width / 2;
    d.hi[1] = .75;
    d.lo[0] = -d.hi[0];
    d.lo[1] = -d.hi[1];
    return d;
}

int main() {
    const auto h = sheetplan::HeadAt({0,1.6,0}, {0,0,-1});
    const std::vector<world::Draw> both{panel(6), panel(.4)}, one{panel(.4)};
    for (int cap : {2048, 2560}) {
        standing::Standing s(true);
        assert(s.Stand(h, both, cap, 0));
        const auto old = s.plan();
        const auto density = s.px().w / old.width;
        // A fruitless check sleeps until the scene changes.
        assert(s.wake() == .25);
        assert(s.Stand(h, both, cap, .25) && s.times() == 1);
        assert(!std::isfinite(s.wake()));
        assert(s.Stand(h, one, cap, 1));
        assert(s.wake() == 1.25);
        assert(s.Stand(h, one, cap, 1.24) && s.times() == 1);
        assert(s.Stand(h, one, cap, s.wake()));
        assert(s.times() == 2 && s.recoveries() == 1 && s.arm() == 3);
        assert(s.px().w / s.plan().width >= density * 1.6);
        assert(s.px().w <= cap && s.px().h <= cap);
        assert(s.planes() == 1 && std::abs((s.plan().centre - old.centre).dot(old.out)) < 1e-6);
        assert(standing::Stable(s.plan(), h, one, .75f));
        // Expansion stays immediate. A second shrink waits out edge oscillation.
        assert(s.Stand(h, both, cap, 1.3) && s.times() == 3);
        assert(s.Stand(h, one, cap, 1.4));
        assert(s.Stand(h, one, cap, 1.7) && s.times() == 3);
        assert(s.wake() == 3.25);
        assert(s.Stand(h, one, cap, s.wake()) && s.times() == 4);
    }
    standing::Standing closed(true), temporary(true);
    for (auto s : {&closed,&temporary}) {
        assert(s->Stand(h, both, 2560, 0, {}, 2));
        assert(s->Stand(h, one, 2560, 1, {}, s == &closed ? 1 : 2));
    }
    assert(closed.wake() == 1.09 && temporary.wake() == 1.25);
    assert(closed.Stand(h, one, 2560, 1.10, {}, 1) && closed.recoveries() == 1);
    assert(temporary.Stand(h, both, 2560, 1.12, {}, 2) && temporary.times() == 1);
    standing::Standing control;
    assert(control.Stand(h, both, 2048, 0) && control.Stand(h, one, 2048, 1));
    assert(!std::isfinite(control.wake()) && control.times() == 1);

    standing::Standing moving(true);
    assert(moving.Stand(h, both, 2048, 0));
    assert(moving.Stand(h, one, 2048, .5));
    const auto turned = standing::Turn(h, .2f);
    assert(moving.Stand(turned, one, 2048, .7));
    assert(moving.Stand(turned, one, 2048, .75) && moving.times() == 1);
    assert(moving.wake() >= .95);
    assert(!moving.Stand(h, {}, 2048, .9));
    assert(!std::isfinite(moving.wake()));
}
