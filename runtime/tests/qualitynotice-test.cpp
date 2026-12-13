#include "../qualitynotice.h"
#include <cassert>

int main() {
    using namespace quality;
    Request live;
    live.LiveDefault(true);
    Session s(live,true);
    assert(State(s,false,false) == Notice::Quiet);
    assert(State(s,true,true) == Notice::Quiet);
    s.pass = "detail";
    assert(State(s,true,false) == Notice::Head);
    assert(State(s,true,true) == Notice::Active);
    for (int i = 0; i < 60; ++i) s.Timed(s.Begin(false),5.);
    assert(State(s,s.Split(2048),true) == Notice::Active);
    s.Lower("spare overlay rejected");
    assert(State(s,false,false) == Notice::Disabled);
    for (auto name : {"fitted","uniform","baseline","shadow"}) {
        assert(live.Parse(name));
        assert(State(Session(live,true),true,false) == Notice::Quiet);
    }
    assert(live.Parse("focus"));
    Session head(live,true);
    head.pass = "detail";
    assert(State(head,true,false) == Notice::Active);

    Notices notices;
    double t = 0;
    auto hold = [&](Notice state, int ticks) {
        int total = 0;
        for (int i = 0; i < ticks; ++i) {
            t += .25;
            const auto n = notices.Update(t,state);
            assert(n == Notice::Quiet || n == state);
            total += n != Notice::Quiet;
        }
        return total;
    };
    assert(!hold(Notice::Active,50));
    assert(!hold(Notice::Head,15));
    assert(!hold(Notice::Quiet,100)); // dashboard, away or hidden
    assert(!hold(Notice::Head,15));
    assert(hold(Notice::Head,2) == 1);
    assert(!hold(Notice::Head,12));
    assert(!hold(Notice::Active,20)); // minimum time between toasts
    assert(hold(Notice::Active,100) == 1);
    assert(!hold(Notice::Disabled,7));
    t += 30; // a suspended process cannot count that time as visible
    assert(!hold(Notice::Disabled,7));
    assert(hold(Notice::Disabled,100) == 1);
    // A miss at every notification poll used to announce a pause even
    // when the great majority of intermediate frames had detail.
    Notices sampled;
    assert(live.Parse("inset"));
    Session room(live,true);
    for (int i=0; i<1800; ++i) {
        room.pass = i%23 ? "detail" : "direct";
        if (i%23 == 0) assert(sampled.Update(i/90.,State(room,true,true)) == Notice::Quiet);
    }
}
