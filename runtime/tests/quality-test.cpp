#include "../quality.h"
#include <cassert>

int main() {
    using namespace quality;
    Request req;
    assert(req.cap() == 1024 && req.cap(true) == 2048);
    assert(req.Parse("baseline") && req.cap() == 2048);
    assert(req.Parse("uniform") && req.cap() == 2560 && !req.Parse("gaze"));
    Session projection(req, false);
    assert(projection.cap == 2048 && projection.mode == Mode::Baseline);
    Session steady(req, true);
    for (int i = 0; i < 7; ++i) steady.Timed(steady.Begin(false), 2.3);
    for (int i = 0; i < 15; ++i) steady.Timed(steady.Begin(true), 4);
    assert(steady.cap == 2560);
    auto stale = steady.Begin(false);
    steady.Timed(stale, 2);
    assert(steady.pending && steady.cap == 2048 && steady.mode == Mode::Fitted);
    steady.Timed(stale, 1);
    assert(steady.valid == 23 && steady.cap == 2048);
    Session lost(req, true);
    for (int i = 0; i < 31; ++i) lost.Begin(false);
    assert(lost.cap == 2048);
    Session transitions(req, true), late(req, true);
    auto show = [](Session &s, double time, bool overlap) {
        s.Begin(overlap);
        s.deadline = time - .001;
        s.Presented(time);
    };
    show(late, 1, false);
    show(late, 2, false);
    assert(late.cap == 2048);
    for (int i = 0; i < 6; ++i) show(transitions, 1 + i * .01, true);
    assert(transitions.cap == 2560);
    show(transitions, 2, false);
    show(transitions, 3, true);
    show(transitions, 3.01, true);
    assert(transitions.cap == 2048 && transitions.handoffs == 2);
    req.side = 1792;
    Session small(req, true);
    assert(small.cap == 1792);
}
