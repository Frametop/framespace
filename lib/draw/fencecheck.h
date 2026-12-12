// A timeout is a retry until the deadline. A missing fence or a wait
// error is terminal. Only a positive signal authorizes publication.
#pragma once

#include <chrono>

namespace vroutput {
enum class Result { Pending, Passed, Failed };

struct Deadline {
    using Clock = std::chrono::steady_clock;
    Clock::time_point started{};
    Result Check(Result result, Clock::time_point now) const {
        if (result == Result::Pending && now - started >= std::chrono::milliseconds(250)) return Result::Failed;
        return result;
    }
};
}  // namespace vroutput
