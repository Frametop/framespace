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
    assert(native.cap == 2560 && !native.Split(2048));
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
    for (auto name : {"uniform", "focus", "inset", "inset-head"}) {
        assert(req.Parse(name));
        Session steady(req,true);
        for (int i=0; i<180; ++i) {
            const auto frame = steady.Begin(false);
            steady.deadline = 1+i*.011;
            steady.Presented(steady.deadline + (i<90 ? -.001 : .001));
            steady.Timed(frame,i<16 ? 1.91 : 5.);
            assert(steady.cap == req.cap() && steady.mode != Mode::Fitted);
        }
        assert(steady.measured == 180 && steady.missed == 90 && steady.valid == 180);
        const auto stale = steady.Begin(false);
        steady.Lower("spare overlay rejected");
        steady.Timed(stale,1.);
        assert(steady.valid == 180 && steady.mode == Mode::Fitted);
    }
    assert(req.Parse("uniform"));
    Session lost(req, true);
    for (int i = 0; i < 31; ++i) lost.Begin(false);
    assert(lost.cap == 2048);
    auto show = [](Session &s, double time, bool overlap) {
        s.Begin(overlap);
        s.deadline = time - .001;
        s.Presented(time);
    };
    assert(req.Parse("focus") && req.cap() == 2560);
    Session dual(req, true);
    show(dual,1,true);
    assert(dual.Detail(true));
    show(dual,1.01,true);
    assert(!dual.Detail(true) && dual.Detail(false));
    show(dual,1.1,false);
    show(dual,1.2,true);
    assert(dual.Detail(true));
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
