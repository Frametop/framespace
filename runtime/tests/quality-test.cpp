#include "../quality.h"
#include <cassert>

int main() {
    using namespace quality;
    Request req;
    assert(req.cap() == 1024 && req.cap(true) == 2048);
    auto live = req;
    live.LiveDefault(true);
    assert(live.mode == Mode::Gaze && live.cap() == 2560);
    assert(Session(live,true).mode == Mode::Focus);
    live.side = 2048;
    assert(Session(live,true).mode == Mode::Fitted);
    auto plain = req;
    plain.LiveDefault(false);
    assert(plain.mode == Mode::Baseline && plain.cap() == 1024);
    for (auto name : {"baseline","fitted","uniform","focus","shadow","gaze"}) {
        Request custom;
        assert(custom.Parse(name));
        custom.LiveDefault(true);
        assert(std::string(Name(custom.mode)) == name);
    }
    assert(req.Parse("baseline") && req.cap() == 2048);
    assert(req.Parse("uniform") && req.cap() == 2560 && !req.Parse("unsupported"));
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
    show(late, 1.01, false);
    assert(late.cap == 2560 && late.missed == 2);
    show(late, 2, false);
    show(late, 2.01, false);
    assert(late.cap == 2048);
    for (int i = 0; i < 6; ++i) show(transitions, 1 + i * .01, true);
    assert(transitions.cap == 2560);
    show(transitions, 2, false);
    show(transitions, 3, true);
    show(transitions, 3.01, true);
    assert(transitions.cap == 2048 && transitions.handoffs == 2);
    assert(req.Parse("focus") && req.cap() == 2560);
    Session split(req, true);
    for (int i = 0; i < 24; ++i) show(split, 1+i*.01, false);
    assert(split.cap == 2560);
    show(split, 1.25, false);
    show(split, 1.26, false);
    assert(split.mode == Mode::Fitted && split.pending && split.cap == 2048);
    Session failed(req, true);
    failed.Lower("focus draw failed");
    assert(failed.mode == Mode::Fitted && failed.pending);
    assert(Session(req, false).mode == Mode::Baseline);
    for (auto name : {"shadow","gaze"}) {
        assert(req.Parse(name) && Eyes(req.mode) && req.cap() == 2560);
        Session eyes(req, true);
        assert(eyes.mode == Mode::Focus && eyes.requested == req.mode);
        eyes.Lower("late frames");
        assert(eyes.mode == Mode::Fitted && eyes.cap == 2048);
    }
    req.side = 1792;
    Session small(req, true);
    assert(small.cap == 1792);
}
