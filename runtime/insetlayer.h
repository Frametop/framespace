// An optional second stereo output. Its colour buffers share the base
// picture's completion fence, so neither pass can be submitted early.
#pragma once
#include "backend.h"
#include "insetpass.h"
#include "../lib/draw/sheet.h"

namespace inset {
class Layer {
public:
    bool Make(const vroutput::Maker &maker, const std::string &key, int order);
    void Free(const vroutput::Maker &maker);
    bool Draw(const backend::Picture &p, const meshgpu::Renderer &renderer, const Plan &base,
              int baseWidth, gaze::Control *eyes, quality::Session &trial);
    bool Publish(quality::Session &trial, const gaze::Control *eyes);
    void Hide();
    std::string Status() const;
    const Plan *shown() const { return active_ >= 0 && shown_.any ? &shown_ : nullptr; }
    // Six imported RGBA buffers, one scratch colour and its multisample depth.
    static constexpr uint64_t bytes = uint64_t(2*width)*height*4*(6+1+kSamples);
private:
    struct Slot {
        sheet::Overlay overlay;
        vroutput::Buffer buffer[3];
        int current = -1, prior = -1;
        double available = 0;
    } slots_[2];
    Pass pass_;
    Skips skips_;
    Fixations fixations_;
    Plan shown_, next_;
    int active_ = -1, pending_ = -1, pick_ = -1;
    int density_ = 0;
    bool steered_ = false;
    void Retire(int index);
};
} // namespace inset
