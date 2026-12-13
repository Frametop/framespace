// The sheet the shared space is shown on (backend.h): a flat picture in the room, as ft-avatars'
// are (lib/draw/sheet.h), that changes places without a flash or a jump. SteamVR doesn't
// always take an overlay's place, size and picture in one frame, so it's two overlays, and
// changeover.h says how one takes over from the other.
#pragma once

#include "../lib/draw/sheet.h"
#include "changeover.h"

#include <string>
#include <utility>

namespace twosheets {

// Where the sheet stands, and how big each eye's picture on it is, in pixels.
struct Place {
    mirror::Glass at;
    int w = 0, h = 0;
};
bool Same(const Place &a, const Place &b);

class Sheet {
public:
    // Overlays `key` and `key`.spare called `name`, each eye's picture `side` pixels square at
    // most, sorted at `order` among the overlays, with smooth edges where the GPU can. False with
    // a line on stderr when they can't be made.
    static bool Admit(int side, int samples, uint64_t scratch);
    bool Verified(int side, int samples, uint64_t scratch);
    // Submit a completed blank image to a hidden overlay before accepting a large pool.
    bool Probe(const vroutput::Maker &maker, const std::string &key);
    bool Make(const vroutput::Maker &maker, const char *key, const char *name, int order, int side, int samples);
    void Free(const vroutput::Maker &maker);

    // Where a picture is wanted besides the one for where the sheet's to be: where it's still seen,
    // on its way elsewhere. Null when that's nowhere else.
    const Place *Still(const Place &to) const;
    // The buffer to draw a picture for a place in, bound: the place it's to be at, or Still's.
    // Each eye's picture goes in the buffer's first rows, the left's in its first columns and the
    // right's straight after.
    bool Reserve(const Place &at);
    void Next(const Place &at);
    GLuint composite() const { return composite_[last_]; }
    void Direct() { glBindFramebuffer(GL_FRAMEBUFFER, out_[last_].fbo); }
    double retry() const { return turn_.releaseAt(); }
    // One fence covers all views of the same pose in this GL context.
    void Submit(const vroutput::Maker &maker);
    // Pictures the GPU has finished go up, and a change of places goes on. Passed when one did. Call
    // it often.
    vroutput::Result Show(const vroutput::Maker &maker);
    // Out of sight until the next picture is up.
    void Hide();

    bool drawing() const { return turn_.drawing(); }     // a picture is with the GPU: Next waits for Show
    bool changing() const { return turn_.changing(); }   // on its way elsewhere: it can't be sent anywhere else yet
    int face() const { return turn_.seen(); }            // which of its overlays is seen
    bool visible() const { return overlay_[turn_.seen()].shown(); }
    uint64_t texture() { return out_[turn_.face(face()).shown].handle; }
    bool smooth() const { return out_.smooth(); }
    // The longest a picture has been seen for during a change of places since the last call, in
    // milliseconds (0: there wasn't one).
    double Longest() { return std::exchange(longest_, 0) * 1000; }
    vr::VROverlayHandle_t handle(int i) const { return overlay_[i].handle(); }

private:
    sheet::View ViewOf(const Place &p) const;

    sheet::Overlay overlay_[2];
    sheet::Buffers out_;
    GLuint composite_[changeover::kBuffers]{};
    Place place_[2];   // each face's
    changeover::Changeover turn_;
    bool failed_ = false, retried_ = false;
    int last_ = -1;   // the last buffer drawn in this submission
    double upAt_[2] = {}, changeAt_ = 0, longest_ = 0;   // seconds
};

}  // namespace twosheets
