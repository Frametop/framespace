#include "../../lib/draw/fencecheck.h"
#include <cassert>

static EGLint reply;
static int waits, destroyed;

int main() {
    using namespace std::chrono_literals;
    using vroutput::Result;
    vroutput::Deadline d{vroutput::Deadline::Clock::now()};
    gpuctx::Procs egl;
    egl.clientWaitSync = [](EGLDisplay, EGLSyncKHR, EGLint, EGLTimeKHR timeout) -> EGLint {
        assert(timeout == 0);
        ++waits;
        return reply;
    };
    egl.destroySync = [](EGLDisplay, EGLSyncKHR) -> EGLBoolean { ++destroyed; return EGL_TRUE; };
    EGLSyncKHR fence = EGL_NO_SYNC_KHR;
    auto poll = [&](auto dt) { return d.Poll(egl, EGL_NO_DISPLAY, fence, d.started + dt); };
    assert(poll(0ms) == Result::Failed && waits == 0);
    fence = &reply;
    reply = EGL_TIMEOUT_EXPIRED_KHR;
    assert(poll(249ms) == Result::Pending && destroyed == 0);
    assert(poll(250ms) == Result::Pending && d.warned && fence && destroyed == 0);
    assert(poll(1s) == Result::Pending && fence && destroyed == 0);
    reply = EGL_CONDITION_SATISFIED_KHR;
    assert(poll(1100ms) == Result::Passed && !fence && destroyed == 1);
    fence = &reply;
    reply = EGL_FALSE;
    assert(poll(1ms) == Result::Failed && !fence && destroyed == 2);
    // A late poll can find a completed draw, including after a system sleep.
    fence = &reply;
    reply = EGL_CONDITION_SATISFIED_KHR;
    assert(poll(2s) == Result::Passed && !fence && destroyed == 3);
}
