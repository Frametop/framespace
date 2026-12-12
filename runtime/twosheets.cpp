// The sheet the shared space is shown on (twosheets.h).
#include "twosheets.h"

#include <algorithm>
#include <chrono>
#include <string>

namespace twosheets {

namespace {

constexpr float kUnseen = 0.0001f;   // metres wide: too small to see

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

}  // namespace

bool Same(const Place &a, const Place &b) {
    auto same = [](const mirror::Vec &p, const mirror::Vec &q) { return p.x == q.x && p.y == q.y && p.z == q.z; };
    return a.w == b.w && a.h == b.h && same(a.at.centre, b.at.centre) && same(a.at.right, b.at.right) && same(a.at.up, b.at.up) &&
           a.at.width == b.at.width && a.at.height == b.at.height;
}

bool Sheet::Make(const vroutput::Maker &maker, const char *key, const char *name, int order, int side, int samples) {
    return overlay_[0].Make(maker, key, name, order) && overlay_[1].Make(maker, (std::string(key) + ".spare").c_str(), name, order) &&
           out_.Make(maker, key, changeover::kBuffers, side, side, samples);
}

void Sheet::Free(const vroutput::Maker &maker) {
    for (sheet::Overlay &o : overlay_) o.Free();
    out_.Free(maker);
    *this = Sheet();
}

sheet::View Sheet::ViewOf(const Place &p) const {
    sheet::View v;
    v.u = float(p.w) / float(out_.w()), v.v = float(p.h) / float(out_.h());
    v.at = p.at, v.stands = true;
    return v;
}

const Place *Sheet::Still(const Place &to) const {
    const Place &seen = place_[turn_.seen()];
    return visible() && !Same(seen, to) ? &seen : nullptr;
}

void Sheet::Next(const Place &at) {
    const int face = Still(at) ? turn_.other() : turn_.seen();
    place_[face] = at;
    last_ = turn_.Next(face);
    glBindFramebuffer(GL_FRAMEBUFFER, out_[last_].fbo);
}

void Sheet::Submit(const vroutput::Maker &maker) {
    vroutput::Fence(maker, out_[last_]);
}

vroutput::Result Sheet::Show(const vroutput::Maker &maker) {
    const double now = Now();
    if (turn_.Goes(now)) overlay_[turn_.other()].Show(false);
    // During a handoff, publish the two pictures together, after the last
    // draw completes. The first may have finished a compositor frame earlier.
    if (turn_.drawing()) {
        const auto result = vroutput::Check(maker, out_[last_]);
        if (result != vroutput::Result::Passed) return result;
    }
    bool up = false;
    for (int f = 0; f < 2; ++f) {
        const changeover::Face &face = turn_.face(f);
        if (face.drawing < 0) continue;
        const bool first = face.shown < 0;
        overlay_[f].Tell(out_[face.drawing], ViewOf(place_[f]));
        turn_.Up(f, now);
        if (f != turn_.seen() && first) changeAt_ = now;
        if (f != turn_.seen() && first) vr::VROverlay()->SetOverlayWidthInMeters(overlay_[f].handle(), kUnseen);
        overlay_[f].Show(true);
        if (f == turn_.seen() && turn_.changing()) longest_ = std::max(longest_, now - std::max(upAt_[f], changeAt_));
        upAt_[f] = now, up = true;
    }
    if (turn_.TakesOver(now)) overlay_[turn_.seen()].Stand(place_[turn_.seen()].at);
    return up ? vroutput::Result::Passed : vroutput::Result::Pending;
}

void Sheet::Hide() {
    for (sheet::Overlay &o : overlay_) o.Show(false);
    turn_.Hidden();
}

}  // namespace twosheets
