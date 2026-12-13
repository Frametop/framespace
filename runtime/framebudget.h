// Judge work a lower cap can actually save. Frame counts avoid charging
// time spent idle, out of view or in standby to the predictor's warmup.
#pragma once
#include <array>
#include <cstddef>

namespace quality {

class Window {
public:
    void Add(bool bad) {
        total_ -= ring_[next_];
        total_ += ring_[next_] = bad;
        next_ = (next_ + 1) % ring_.size();
        if (count_ < ring_.size()) ++count_;
        run_ = bad ? run_ + 1 : 0;
    }
    unsigned run() const { return run_; }
    bool full() const { return count_ == ring_.size(); }
    unsigned bad() const { return total_; }
    void Break() { run_ = 0; }
private:
    std::array<bool,60> ring_{};
    unsigned total_ = 0, run_ = 0;
    size_t next_ = 0, count_ = 0;
};

struct FrameBudget {
    Window misses, slow;
    unsigned warm = 24, severe = 0;
    bool Late(bool late) {
        if (warm) { --warm; return false; }
        misses.Add(late);
        return misses.run() >= 8 || (misses.full() && misses.bad() >= 18);
    }
    bool Cost(double ms) {
        slow.Add(ms > 1.9);
        severe = ms > 4 ? severe + 1 : 0;
        return severe >= 6 || slow.run() >= 16 || (slow.full() && slow.bad() >= 45);
    }
    void Break() { misses.Break(); slow.Break(); severe = 0; }
    bool Overloaded() const {
        return misses.run() >= 12 || (misses.full() && misses.bad() >= 30);
    }
    bool Healthy() const {
        return misses.full() && misses.bad() <= 9 && !misses.run() &&
               slow.full() && slow.bad() <= 20 && !slow.run();
    }
};
} // namespace quality
