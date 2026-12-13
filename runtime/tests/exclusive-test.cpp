#include "../exclusive.h"
#include <cassert>

int main() {
    using ftscene::Kind;
    space::Exclusive state;
    assert(state.due(0) && !state.paused());
    state.Observe(0,Kind::Game,false);
    assert(state.paused() && !state.due(1));
    state.Changed();
    assert(state.due(1));
    state.Observe(1,Kind::None,false);
    state.Observe(400000000,Kind::Game,false);
    assert(state.paused());
    state.Observe(500000000,Kind::None,false);
    state.Observe(900000000,Kind::None,false);
    assert(state.paused());
    assert(state.due(1000000000));
    state.Observe(1000000000,Kind::None,false);
    assert(!state.paused());
    state.Observe(1100000000,Kind::Link,false);
    assert(!state.paused());
    state.Observe(1200000000,Kind::Link,true);
    assert(state.paused());
}
