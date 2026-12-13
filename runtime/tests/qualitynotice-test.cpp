#include "../qualitynotice.h"
#include <cassert>

int main() {
    using namespace quality;
    Request live;
    live.LiveDefault(true);
    Session s(live,true);
    assert(State(s,false,false) == Notice::Direct);
    assert(State(s,true,true) == Notice::Base);
    s.pass = "detail";
    assert(State(s,true,false) == Notice::Head);
    assert(State(s,true,true) == Notice::Active);
    for (int i = 0; i < 6; ++i) s.Timed(s.Begin(false),5.);
    assert(State(s,s.Split(2048),true) == Notice::Active);
    for (int i = 0; i < 6; ++i) s.Timed(s.Begin(false),5.);
    assert(State(s,s.Split(2048),false) == Notice::Budget);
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
    assert(!hold(Notice::Budget,7));
    t += 30; // a suspended process cannot count that time as visible
    assert(!hold(Notice::Budget,7));
    assert(hold(Notice::Budget,100) == 1);
    assert(hold(Notice::Direct,100) == 1);
    assert(hold(Notice::Active,100) == 1);
    assert(!hold(Notice::Direct,100));
}
