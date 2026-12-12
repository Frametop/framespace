// A flat picture ft-avatars shows in the room, drawn afresh many times a second: a SteamVR
// overlay showing both eyes' views side by side, and the three buffers it is drawn through
// (vroutput.h): the one shown, the one shown before it (SteamVR may still be reading it), and
// one being drawn. They share a depth buffer: one is drawn at a time. The mirror is one, and so
// is your own body below you. The shared space's, which changes places without a jump, is made
// of the same parts (runtime/twosheets.h).
#pragma once

#include "mirror.h"
#include "vroutput.h"

#include <vector>

namespace sheet {

// The buffers pictures are drawn in, 2 x `w` by `h` pixels, with one depth buffer between them.
class Buffers {
public:
    // `samples` over 1 smooths edges with that many a pixel, where the GPU can. False with a line
    // on stderr, about `name`, when they can't be made.
    bool Make(const vroutput::Maker &maker, const char *name, int count, int w, int h, int samples = 0);
    void Free(const vroutput::Maker &maker);
    vroutput::Buffer &operator[](int i) { return out_[size_t(i)]; }
    bool smooth() const { return smooth_; }   // they took Make's samples
    int w() const { return w_; }
    int h() const { return h_; }

private:
    bool Smooth(const vroutput::Maker &maker, int samples);
    void Plain();

    std::vector<vroutput::Buffer> out_;
    std::vector<GLuint> texture_;
    GLuint depth_ = 0;
    int w_ = 0, h_ = 0;
    bool smooth_ = false;
};

// How an overlay shows a buffer.
struct View {
    float u = 1, v = 1;   // how much of the buffer is the picture
    mirror::Glass at;
    bool stands = false;   // it stands at `at`; otherwise it's left where it is
};

// An overlay that shows those buffers, side by side for the two eyes.
class Overlay {
public:
    bool Make(const vroutput::Maker &maker, const char *key, const char *name, int order);
    void Free();
    bool Stand(const mirror::Glass &at);
    bool Tell(vroutput::Buffer &buffer, const View &view);   // shows a buffer; SteamVR is told no more than has changed
    bool Show(bool on);
    bool Clear();
    bool shown() const { return shown_; }
    vr::VROverlayHandle_t handle() const { return overlay_; }

private:
    vr::VROverlayHandle_t overlay_ = vr::k_ulOverlayHandleInvalid;
    View told_;
    bool shown_ = false;
};

class Sheet {
public:
    // An overlay `key` (SteamVR's name for it) called `name`, 2 x `w` by `h` pixels, sorted at
    // `order` among the overlays. False with a line on stderr when it can't be made.
    bool Make(const vroutput::Maker &maker, const char *key, const char *name, int order, int w, int h);
    void Free(const vroutput::Maker &maker);

    // Where it is in the room from now on.
    void Stand(const mirror::Glass &at) { overlay_.Stand(at); }
    // The buffer to draw next, bound: neither the one shown nor the one before it. `at`: where
    // the sheet is to be once this picture is up (for one that moves with what it shows).
    vroutput::Buffer &Next(const mirror::Glass *at = nullptr);
    // A buffer the GPU has finished goes up, and the sheet is shown if it wasn't. Passed when one did.
    vroutput::Result Show(const vroutput::Maker &maker);
    // Out of sight until the next picture is up.
    void Hide() { overlay_.Show(false); }

    bool drawing() const { return drawing_ >= 0; }   // a picture is with the GPU: Next waits for Show
    bool visible() const { return overlay_.shown(); }

private:
    Overlay overlay_;
    Buffers out_;
    View view_[3];
    int shown_ = -1, before_ = -1, drawing_ = -1;
};

}  // namespace sheet
