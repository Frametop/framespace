// Optional pacing feedback. Only the observer can see buffer identities. Never
// use an observation to retire a texture or override an application's fence.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace latch {
struct Frame {
    uint64_t overlay = 0, texture = 0, revision = 0;
    int cap = 0;
    bool detail = false;
    double deadline = 0; // Monotonic seconds. Zero excludes handoffs and untimed pictures.
};

struct History {
    uint64_t accepted = 0, selected = 0, held = 0, behind = 0, unknown = 0;
    uint64_t detail = 0, reduced = 0, timeouts = 0, errors = 0;
    uint64_t hints = 0;
    Frame current{};
    uint64_t epoch = 0;

    void Hide() {
        ++epoch;
        current = {};
        last_ = 0;
        slots_ = {};
    }
    void Submit(Frame f) {
        if (current.overlay != f.overlay) Hide();
        current = f;
        ++accepted;
        // If the compositor never showed a newer generation in between,
        // the old and new uses of this texture cannot be told apart.
        for (auto &slot : slots_) if (slot.frame.texture == f.texture) {
            const bool ambiguous = last_ <= slot.generation;
            slot = {f,accepted,ambiguous};
            return;
        }
        for (auto &slot : slots_) if (!slot.generation) {
            slot = {f,accepted,false};
            return;
        }
        // Unexpected pool resize. Discard history until the next submission.
        Hide();
        ++unknown;
    }
    // Accept evidence only for a revision already pending before the
    // wait, still current after the query, and past its intended deadline.
    uint64_t Observe(uint64_t faceEpoch, uint64_t atSignal, uint64_t texture,
                     uint64_t beforeWait = 0, double signal = 0) {
        if (!texture || epoch != faceEpoch || accepted != atSignal) { ++unknown; return 0; }
        for (auto &slot : slots_) if (slot.frame.texture == texture) {
            if (slot.ambiguous || slot.generation < last_) break;
            uint64_t hint = 0;
            if (slot.generation < accepted) {
                ++behind;
                const double age = signal-current.deadline;
                if (beforeWait == accepted && current.detail && current.deadline > 0 &&
                    age >= 0 && age <= .020 && current.revision > hinted_) {
                    ++hints;
                    hint = hinted_ = current.revision;
                }
            }
            if (last_ == slot.generation) { ++held; return hint; }
            ++selected;
            detail += slot.frame.detail;
            reduced += slot.frame.detail && slot.frame.cap == 2048;
            last_ = slot.generation;
            return hint;
        }
        ++unknown;
        return 0;
    }
private:
    struct Slot { Frame frame; uint64_t generation; bool ambiguous; };
    std::array<Slot,6> slots_{};
    uint64_t last_ = 0, hinted_ = 0;
};

class Observer {
public:
    Observer();
    ~Observer();
    void Start();
    void Stop();
    void Submit(Frame f);
    void Hide();
    uint64_t TakeHint();
    std::string Status();
private:
    struct Worker;
    std::unique_ptr<Worker> worker_;
};
} // namespace latch
