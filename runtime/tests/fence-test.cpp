#include "../../lib/draw/fencecheck.h"
#include <cassert>

int main() {
    using namespace std::chrono_literals;
    using vroutput::Result;
    vroutput::Deadline d{vroutput::Deadline::Clock::now()};
    assert(d.Check(Result::Pending, d.started + 249ms) == Result::Pending);
    assert(d.Check(Result::Pending, d.started + 250ms) == Result::Failed);
    assert(d.Check(Result::Failed, d.started + 1ms) == Result::Failed);
    // A late poll can find a completed draw, including after a system sleep.
    assert(d.Check(Result::Passed, d.started + 2s) == Result::Passed);
}
