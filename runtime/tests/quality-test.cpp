#include "../quality.h"
#include <cassert>

int main() {
    using namespace quality;
    Request req;
    assert(req.cap() == 1024 && req.cap(true) == 2048);
    auto live = req;
    live.LiveDefault(true);
    assert(live.mode == Mode::Inset && live.cap() == 2048);
    Session inset(live,true);
    inset.insetUseful = false;
    assert(!inset.Split(2048));
    auto sized = req;
    sized.side = 1536;
    sized.LiveDefault(true);
    assert(Session(sized,true).mode == Mode::Fitted);
    assert(live.Parse("gaze") && live.cap() == 2560);
    assert(Session(live,true).mode == Mode::Focus);
    Session native(live,true);
    assert(!native.Split(2175) && !native.Split(2304) && native.Split(2305));
    for (int i=0; i<6; ++i) native.Timed(native.Begin(false,true), 5.);
    assert(native.retrying() && native.Split(2048));
    live.side = 2048;
    assert(Session(live,true).mode == Mode::Fitted);
    auto plain = req;
    plain.LiveDefault(false);
    assert(plain.mode == Mode::Baseline && plain.cap() == 1024);
    for (auto name : {"baseline","fitted","uniform","focus","shadow","gaze","inset","inset-head"}) {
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
    for (int i = 0; i < 15; ++i) steady.Timed(steady.Begin(false), 2.3);
    for (int i = 0; i < 15; ++i) steady.Timed(steady.Begin(true), 4);
    assert(steady.cap == 2560);
    for (int i = 0; i < 15; ++i) steady.Timed(steady.Begin(false), 2.3);
    auto stale = steady.Begin(false);
    steady.Timed(stale, 2);
    assert(steady.pending && steady.cap == 2048 && steady.mode == Mode::Fitted);
    steady.Timed(stale, 1);
    assert(steady.valid == 46 && steady.cap == 2048);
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
    assert(late.cap == 2560);
    for (int i = 0; i < 28; ++i) {
        show(late, 2.02+i*.01, false);
        late.Timed(late.last, 1.);
    }
    assert(late.cap == 2048);
    for (int i = 0; i < 6; ++i) show(transitions, 1 + i * .01, true);
    assert(transitions.cap == 2560);
    show(transitions, 2, false);
    show(transitions, 3, true);
    show(transitions, 3.01, true);
    assert(transitions.cap == 2560 && transitions.handoffs == 2);
    show(transitions, 3.5, false);
    show(transitions, 4, true);
    show(transitions, 4.01, true);
    assert(transitions.cap == 2048 && transitions.handoffs == 3);
    assert(req.Parse("focus") && req.cap() == 2560);
    Session dual(req, true);
    show(dual,1,true);
    assert(dual.Detail(true));
    show(dual,1.01,true);
    assert(!dual.Detail(true) && dual.Detail(false));
    show(dual,1.1,false);
    show(dual,1.2,true);
    assert(dual.Detail(true));
    Session split(req, true);
    for (int i = 0; i < 24; ++i) { show(split, 1+i*.01, false); split.Timed(split.last, 1.); }
    assert(split.cap == 2560);
    // Two cold frames, a pause, then a small direct view cannot turn
    // foveation off before it has a chance to be used.
    auto present = [](Session &s, double t, bool large, bool late, double ms) {
        const auto pic = s.Begin(false, large);
        s.deadline = t + (late ? -.001 : .001);
        s.Presented(t);
        s.Timed(pic,ms);
    };
    for (int i = 0; i < 80; ++i) present(split, 21+i*.01, false, true, 5.);
    for (int i = 0; i < 60; ++i) present(split, 22+i*.01, true, i%12<2, 1.);
    assert(split.mode == Mode::Focus);
    const auto previous = split.last;
    for (int i = 0; i < 8; ++i) present(split, 23+i*.01, true, true, 1.);
    assert(split.mode == Mode::Focus && split.retrying() && split.pending && split.cap == 2048);
    assert(split.Split(2048) && !split.Split(1792));
    for (int i = 0; i < 65; ++i) present(split, 24+i*.01, true, false, 1.);
    split.Retry(28);
    assert(split.cap == 2048);
    // Small direct draws cannot make the reduced stereo pass look overloaded.
    for (int i = 0; i < 60; ++i) present(split, 30+i*.01, false, true, 5.);
    for (int i = 0; i < 15; ++i) present(split, 34+i*.01, true, i%2 == 0, 4.);
    assert(split.Split(2048));
    split.Retry(35);
    assert(split.cap == 2048);
    for (int i = 0; i < 60; ++i) present(split, 36+i*.01, true, false, 1.);
    split.Retry(37);
    assert(split.cap == 2560 && split.mode == Mode::Focus && split.pending && !split.retrying());
    const auto valid = split.valid;
    split.Timed(previous, 100.);
    assert(split.valid == valid);
    for (int i = 0; i < 6; ++i) present(split, 38+i*.01, true, false, 5.);
    assert(split.retrying());
    for (int i = 0; i < 60; ++i) present(split, 40+i*.01, true, false, 1.);
    split.Retry(50);
    assert(split.cap == 2048);
    split.Lower("spare overlay rejected");
    split.Retry(70);
    assert(split.cap == 2048 && !split.retrying());
    Session sustained(req, true);
    for (int i = 0; i < 84; ++i) present(sustained, 1+i*.01, true, i%3 == 0, 1.);
    assert(sustained.retrying() && sustained.Split(2048));
    for (int i = 0; i < 12; ++i) present(sustained, 2+i*.01, true, true, 1.);
    assert(sustained.mode == Mode::Fitted && sustained.retrying() && !sustained.Split(2048));
    for (int i = 0; i < 60; ++i) present(sustained, 3+i*.01, false, false, 1.);
    sustained.Retry(13);
    assert(sustained.cap == 2048 && sustained.Split(2048));
    for (int i = 0; i < 60; ++i) present(sustained, 14+i*.01, true, false, 1.);
    sustained.Retry(24);
    assert(sustained.cap == 2560 && sustained.Split(2560) && !sustained.Split(2048));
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
