// Isolate the newer optional interface from the rendering SDK. OpenVR
// was initialized by the main thread and remains up until Stop returns.
#include "latch.h"
#include <atomic>
#include <chrono>
#include <ctime>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <system_error>
#define vr latch_sdk
#include <openvr029.h>
#undef vr

namespace latch {
struct Observer::Worker {
    latch_sdk::IVROverlay *api = nullptr;
    std::thread thread;
    std::mutex lock;
    std::condition_variable wake;
    bool done = false;
    History history;
    std::atomic<uint64_t> hint{0};

    void Run() {
        std::unique_lock guard(lock);
        uint64_t previous = 0;
        unsigned idle = 0;
        while (!done) {
            // A static scene needs no observer once a few refreshes passed.
            wake.wait(guard,[&]{ return done || (history.current.overlay &&
                (previous != history.accepted || idle < 8)); });
            idle = previous == history.accepted ? idle+1 : 0;
            previous = history.accepted;
            if (done) break;
            const auto epoch = history.epoch;
            const auto face = history.current.overlay;
            guard.unlock();
            const auto result = api->WaitLatchSync(25);
            timespec ts{};
            clock_gettime(CLOCK_MONOTONIC,&ts);
            const double signal = ts.tv_sec + ts.tv_nsec * 1e-9;
            guard.lock();
            if (done) break;
            if (result) {
                if (result == latch_sdk::VROverlayError_TimedOut) ++history.timeouts;
                else ++history.errors;
                wake.wait_for(guard,std::chrono::milliseconds(100),[&]{return done;});
                continue;
            }
            const auto serial = history.accepted;
            guard.unlock();
            latch_sdk::SharedTextureHandle_t texture{};
            const auto error = api->GetOverlayLatchedTexture(face,&texture);
            guard.lock();
            if (error) ++history.errors;
            else if (auto id = history.Observe(epoch,serial,texture,previous,signal)) hint.store(id);
        }
    }
};

Observer::Observer() = default;
Observer::~Observer() { Stop(); }
void Observer::Start() {
    using namespace latch_sdk;
    if (!VR_IsInterfaceVersionValid(IVROverlay_Version)) return;
    EVRInitError error{};
    auto *api = static_cast<IVROverlay *>(VR_GetGenericInterface(IVROverlay_Version,&error));
    if (error || !api) return;
    worker_ = std::make_unique<Worker>();
    worker_->api = api;
    try { worker_->thread = std::thread(&Worker::Run,worker_.get()); }
    catch (const std::system_error &) { worker_.reset(); }
}
void Observer::Stop() {
    if (!worker_) return;
    {
        std::lock_guard guard(worker_->lock);
        worker_->done = true;
    }
    worker_->wake.notify_one();
    worker_->thread.join();
    worker_.reset();
}
void Observer::Hide() {
    if (!worker_) return;
    std::lock_guard guard(worker_->lock);
    worker_->history.Hide();
    worker_->hint.store(0);
}
void Observer::Submit(Frame f) {
    if (!worker_) return;
    std::lock_guard guard(worker_->lock);
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC,&ts);
    f.submittedAt = ts.tv_sec + ts.tv_nsec * 1e-9;
    worker_->history.Submit(f);
    worker_->wake.notify_one();
}
uint64_t Observer::TakeHint() {
    return worker_ ? worker_->hint.exchange(0) : 0;
}
std::string Observer::Status() {
    if (!worker_) return "latch unavailable";
    History h;
    {
        std::lock_guard guard(worker_->lock);
        h = worker_->history;
    }
    using std::to_string;
    std::string timing = ", uncovered to selection ms <=11/22/25/50/over";
    for (auto n : h.correction) timing += " " + to_string(n);
    timing += ", unconfirmed " + to_string(h.unseen);
    return "latch selected/accepted " + to_string(h.selected)+"/"+to_string(h.accepted) +
        ", detail/reduced " + to_string(h.detail)+"/"+to_string(h.reduced) +
        ", repeated/behind " + to_string(h.held)+"/"+to_string(h.behind) +
        ", unknown/timeouts/errors " + to_string(h.unknown)+"/"+to_string(h.timeouts)+"/"+to_string(h.errors) +
        ", pacing hints " + to_string(h.hints) + timing;
}
} // namespace latch
