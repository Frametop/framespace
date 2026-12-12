// The sheet the shared space is shown on (twosheets.h).
#include "twosheets.h"

#include <gbm.h>
#include <unistd.h>
#include <cstdio>
#include <fstream>
#include <thread>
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

// The trial must fit alongside the compositor and apps. The target allowance
// includes one shared multisample depth buffer and extra space for driver metadata.
bool Sheet::Admit(int side, int samples, uint64_t scratch) {
    GLint tex = 0, rb = 0, view[2]{};
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &tex);
    glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &rb);
    glGetIntegerv(GL_MAX_VIEWPORT_DIMS, view);
    if (std::min({tex, rb, view[0]}) < side * 2 || view[1] < side) return false;
    std::ifstream mem("/proc/meminfo");
    std::string key, unit;
    uint64_t kb = 0;
    while (mem >> key >> kb >> unit) {
        if (key == "MemAvailable:") return kb >= 1024 * 1024 &&
            scratch + 8ULL * side * side * (changeover::kBuffers + samples) <= (480ULL << 20);
    }
    return false;
}

bool Sheet::Verified(int side, int samples, uint64_t scratch) {
    if (!smooth()) return false;
    uint64_t bytes = scratch + 8ULL * side * side * samples;
    for (int i = 0; i < changeover::kBuffers; ++i) {
        auto &image = out_[i];
        glBindFramebuffer(GL_FRAMEBUFFER, image.fbo);
        GLint actual = 0;
        glGetIntegerv(GL_SAMPLES, &actual);
        if (actual != samples || glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
        if (scratch) {
            // The resolve pass writes the imported colour directly, without
            // a second MSAA resolve. Keep the original FBO for direct fallback.
            glGenFramebuffers(1, &composite_[i]);
            if (!composite_[i]) return false;
            glBindFramebuffer(GL_FRAMEBUFFER, composite_[i]);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, image.rb);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return false;
            glGetIntegerv(GL_SAMPLES, &actual);
            if (actual > 1) return false;
        }
        const int planes = gbm_bo_get_plane_count(image.bo);
        if (planes < 1 || planes > 4) return false;
        for (int j = 0; j < planes; ++j) {
            const int fd = gbm_bo_get_fd_for_plane(image.bo, j);
            if (fd < 0) return false;
            const auto size = lseek(fd, 0, SEEK_END);
            close(fd);
            if (size <= 0) return false;
            // Counting a shared backing once per plane is conservative.
            bytes += uint64_t(size);
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    std::printf("space: stereo targets %.1f MiB, %dx samples\n", double(bytes) / (1 << 20), samples);
    return bytes <= (480ULL << 20) && glGetError() == GL_NO_ERROR;
}

bool Sheet::Probe(const vroutput::Maker &maker, const std::string &key) {
    auto &image = out_[changeover::kBuffers - 1];
    const GLuint plain = composite_[changeover::kBuffers - 1];
    glBindFramebuffer(GL_FRAMEBUFFER, plain ? plain : image.fbo);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (glGetError() != GL_NO_ERROR) return false;
    vroutput::Fence(maker, image);
    const double until = Now() + .25;
    for (;;) {
        const auto result = vroutput::Check(maker, image);
        if (result == vroutput::Result::Passed) break;
        if (result == vroutput::Result::Failed || Now() >= until) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    sheet::Overlay probe;
    if (!probe.Make(maker, (key + ".probe").c_str(), "FrameSpace import check", 0)) return false;
    const bool accepted = probe.Tell(image, sheet::View{});
    const bool cleared = probe.Clear();
    probe.Free();
    // Never displayed. Leave a full compositor retirement interval before reuse.
    if (accepted) std::this_thread::sleep_for(std::chrono::duration<double>(changeover::kTaken));
    return accepted && cleared;
}

bool Sheet::Make(const vroutput::Maker &maker, const char *key, const char *name, int order, int side, int samples) {
    return overlay_[0].Make(maker, key, name, order) && overlay_[1].Make(maker, (std::string(key) + ".spare").c_str(), name, order) &&
           out_.Make(maker, key, changeover::kBuffers, side, side, samples);
}

void Sheet::Free(const vroutput::Maker &maker) {
    for (sheet::Overlay &o : overlay_) o.Free();
    glDeleteFramebuffers(changeover::kBuffers, composite_);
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

bool Sheet::Reserve(const Place &at) {
    return turn_.Reserve(Still(at) != nullptr, Now());
}

void Sheet::Next(const Place &at) {
    const int face = Still(at) ? turn_.other() : turn_.seen();
    place_[face] = at;
    last_ = turn_.face(face).drawing;
    glBindFramebuffer(GL_FRAMEBUFFER, out_[last_].fbo);
}

void Sheet::Submit(const vroutput::Maker &maker) {
    vroutput::Fence(maker, out_[last_]);
}

vroutput::Result Sheet::Show(const vroutput::Maker &maker) {
    const double now = Now();
    if (failed_ || (turn_.Goes(now) && !overlay_[turn_.other()].Show(false))) return vroutput::Result::Failed;
    // During a handoff, publish the two pictures together, after the last
    // draw completes. The first may have finished a compositor frame earlier.
    if (turn_.drawing()) {
        const auto result = vroutput::Check(maker, out_[last_]);
        if (result != vroutput::Result::Passed) return result;
    }
    bool up = false;
    for (int f : {turn_.seen(), turn_.other()}) {
        const changeover::Face &face = turn_.face(f);
        if (face.drawing < 0) continue;
        const bool first = face.shown < 0;
        if (!overlay_[f].Tell(out_[face.drawing], ViewOf(place_[f])) ||
            (f != turn_.seen() && first && vr::VROverlay()->SetOverlayWidthInMeters(overlay_[f].handle(), kUnseen)) ||
            !overlay_[f].Show(true)) {
            if (f == turn_.seen() || !overlay_[f].Clear() || retried_) return vroutput::Result::Failed;
            turn_.AbortSpare(Now());
            retried_ = true;
            std::fprintf(stderr, "space: spare overlay rejected. Holding the current face until retry.\n");
            break;
        }
        turn_.Up(f, now);
        if (f != turn_.seen() && first) changeAt_ = now;
        if (f == turn_.seen() && turn_.changing()) longest_ = std::max(longest_, now - std::max(upAt_[f], changeAt_));
        upAt_[f] = now, up = true;
    }
    if (turn_.TakesOver(now)) {
        if (!overlay_[turn_.seen()].Stand(place_[turn_.seen()].at)) return vroutput::Result::Failed;
        retried_ = false;
    }
    return up ? vroutput::Result::Passed : vroutput::Result::Pending;
}

void Sheet::Hide() {
    for (sheet::Overlay &o : overlay_) if (!o.Show(false)) failed_ = true;
    turn_.Hidden();
}

}  // namespace twosheets
