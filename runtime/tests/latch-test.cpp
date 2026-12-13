#include "../latch.h"
#include <cassert>

int main() {
    latch::History live;
    live.Submit({4,10,1,2560,true,1.,.999});
    live.Submit({4,11,2,2560,true,1.011,1.010,1.003});
    assert(!live.Observe(live.epoch,2,10,1,1.0115)); // Too close to the signal.
    assert(live.Observe(live.epoch,2,10,1,1.013)==2);
    assert(!live.Observe(live.epoch,2,10,1,1.014)); // Already handled.
    live.Submit({4,12,3,2560,true,1.022,1.023,1.003});
    assert(!live.Observe(live.epoch,3,10,2,1.026)); // Missed locally.
    live.Observe(live.epoch,3,12,2,1.026);
    live.Observe(live.epoch,3,12,3,1.037);
    assert(live.correction[2]==1 && live.unseen==0);
    live.Submit({4,13,4,2560,true,1.044,1.043,1.038});
    live.Hide();
    assert(live.unseen==1);
    latch::History observer;
    observer.Submit({1,11,1,2560,true,1});
    assert(!observer.Observe(observer.epoch,1,11,1,1.001));
    observer.Submit({1,12,2,2560,true,1.011});
    auto behind = [&](uint64_t before, double signal) {
        return observer.Observe(observer.epoch,observer.accepted,11,before,signal);
    };
    assert(!behind(1,1.012)); // Submitted during the wait.
    assert(!behind(2,1.010)); // Not due yet.
    assert(behind(2,1.012)==2 && !behind(2,1.013));
    observer.Submit({1,13,3,2560,true,0}); // Overlap or missing display clock.
    assert(!behind(3,1.022));
    observer.Submit({1,14,4,2560,false,1.033});
    assert(!behind(4,1.034));
    observer.Submit({1,15,5,2560,true,1.044});
    assert(!behind(5,1.09));
    assert(!observer.Observe(observer.epoch,4,11,5,1.045));
    const auto epoch = observer.epoch;
    observer.Hide();
    assert(!observer.Observe(epoch,5,11,5,1.045) && observer.hints == 1);
    latch::History h;
    auto signal = [&](uint64_t texture){ h.Observe(h.epoch,h.accepted,texture); };
    h.Submit({1,11,1,2560,true});
    signal(11);
    signal(11);
    assert(h.detail==1 && h.held==1 && !h.behind);
    h.Submit({1,12,2,2048,true});
    signal(11);
    signal(12);
    assert(h.selected==2 && h.reduced==1 && h.held==2 && h.behind==1);
    h.Submit({1,11,3});
    h.Observe(h.epoch,2,11);
    signal(11);
    assert(h.selected==3 && h.unknown==1);
    h.Submit({1,12,4});
    h.Submit({1,11,5});
    signal(11); // No observed intervening selection.
    signal(77);
    assert(h.unknown==3);
    const auto old = h.epoch;
    h.Submit({2,11,6});
    h.Observe(old,6,11);
    signal(11);
    h.Hide();
    signal(11);
    assert(h.unknown==5 && h.selected==4 && !h.current.overlay);
}
