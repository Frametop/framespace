#include "../latch.h"
#include <cassert>

int main() {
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
