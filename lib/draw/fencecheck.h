// A timeout remains retryable after the warning. A missing fence or a wait
// error is terminal. Only a positive signal authorizes publication.
#pragma once

#include "gpuctx.h"

#include <chrono>

namespace vroutput {
enum class Result { Pending, Passed, Failed };

struct Deadline {
    using Clock = std::chrono::steady_clock;
    Clock::time_point started{};
    bool warned = false;
    Result Poll(const gpuctx::Procs &egl, EGLDisplay display, EGLSyncKHR &fence, Clock::time_point now) {
        if (fence == EGL_NO_SYNC_KHR) return Result::Failed;
        const EGLint result = egl.clientWaitSync(display, fence, 0, 0);
        if (result == EGL_TIMEOUT_EXPIRED_KHR) {
            if (!warned && now - started >= std::chrono::milliseconds(250)) {
                std::fprintf(stderr, "space: GPU fence still pending after 250 ms, keeping the previous frame\n");
                warned = true;
            }
            return Result::Pending;
        }
        egl.destroySync(display, fence);
        fence = EGL_NO_SYNC_KHR;
        return result == EGL_CONDITION_SATISFIED_KHR ? Result::Passed : Result::Failed;
    }
};
}  // namespace vroutput
