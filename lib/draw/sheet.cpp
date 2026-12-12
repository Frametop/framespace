// A flat picture shown in the room (sheet.h).
#include "sheet.h"

#include <GLES2/gl2ext.h>

#include <cstdio>
#include <cstring>

namespace sheet {

namespace {

bool Same(const mirror::Glass &a, const mirror::Glass &b) {
    auto same = [](const mirror::Vec &p, const mirror::Vec &q) { return p.x == q.x && p.y == q.y && p.z == q.z; };
    return same(a.centre, b.centre) && same(a.right, b.right) && same(a.up, b.up) && same(a.out, b.out) && a.width == b.width && a.height == b.height;
}

}  // namespace

bool Buffers::Make(const vroutput::Maker &maker, const char *name, int count, int w, int h, int samples) {
    w_ = w, h_ = h;
    out_.resize(size_t(count));
    for (vroutput::Buffer &b : out_)
        if (!vroutput::Make(maker, 2 * w, h, b)) return false;
    if (samples > 1 && Smooth(maker, samples)) return true;
    Plain();
    for (const vroutput::Buffer &b : out_) {
        glBindFramebuffer(GL_FRAMEBUFFER, b.fbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return std::fprintf(stderr, "%s: no depth for %s's buffers\n", maker.who, name), false;
    }
    return true;
}

// A depth buffer with one sample a pixel, and the buffers' colour as vroutput made it.
void Buffers::Plain() {
    glGenRenderbuffers(1, &depth_);
    glBindRenderbuffer(GL_RENDERBUFFER, depth_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8_OES, 2 * w_, h_);
}

// The buffers drawn with several samples a pixel, which the GPU keeps in its tile memory and
// averages as it writes them out (EXT_multisampled_render_to_texture): they cost no memory of
// their own. False, with everything as it was, when it can't.
bool Buffers::Smooth(const vroutput::Maker &maker, int samples) {
    const char *ext = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
    const auto storage = reinterpret_cast<PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC>(eglGetProcAddress("glRenderbufferStorageMultisampleEXT"));
    const auto attach = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC>(eglGetProcAddress("glFramebufferTexture2DMultisampleEXT"));
    if (!ext || !std::strstr(ext, "GL_EXT_multisampled_render_to_texture") || !storage || !attach || !maker.egl.imageTargetTexture) return false;
    glGenRenderbuffers(1, &depth_);
    glBindRenderbuffer(GL_RENDERBUFFER, depth_);
    storage(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8_OES, 2 * w_, h_);
    texture_.resize(out_.size());
    glGenTextures(GLsizei(texture_.size()), texture_.data());
    smooth_ = true;
    for (size_t i = 0; i < out_.size() && smooth_; ++i) {
        glBindTexture(GL_TEXTURE_2D, texture_[i]);
        maker.egl.imageTargetTexture(GL_TEXTURE_2D, out_[i].image);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, out_[i].fbo);
        attach(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture_[i], 0, samples);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
        smooth_ = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    if (smooth_) return true;
    std::fprintf(stderr, "%s: no edge smoothing: the GPU won't draw its buffers %dx\n", maker.who, samples);
    for (const vroutput::Buffer &b : out_) {
        glBindFramebuffer(GL_FRAMEBUFFER, b.fbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, b.rb);
    }
    glDeleteTextures(GLsizei(texture_.size()), texture_.data()), glDeleteRenderbuffers(1, &depth_);
    texture_.clear(), depth_ = 0;
    while (glGetError() != GL_NO_ERROR) {}
    return false;
}

void Buffers::Free(const vroutput::Maker &maker) {
    for (vroutput::Buffer &b : out_) vroutput::Free(maker, b);
    if (depth_) glDeleteRenderbuffers(1, &depth_);
    if (!texture_.empty()) glDeleteTextures(GLsizei(texture_.size()), texture_.data());
    *this = Buffers();
}

bool Overlay::Make(const vroutput::Maker &maker, const char *key, const char *name, int order) {
    if (vr::VROverlay()->CreateOverlay(key, name, &overlay_) != vr::VROverlayError_None) {
        std::fprintf(stderr, "%s: can't create the overlay %s (already running?)\n", maker.who, key);
        overlay_ = vr::k_ulOverlayHandleInvalid;
        return false;
    }
    vr::VROverlay()->SetOverlayFlag(overlay_, vr::VROverlayFlags_SideBySide_Parallel, true);
    vr::VROverlay()->SetOverlaySortOrder(overlay_, uint32_t(order));
    return true;
}

void Overlay::Free() {
    if (overlay_ != vr::k_ulOverlayHandleInvalid) vr::VROverlay()->DestroyOverlay(overlay_);
    *this = Overlay();
}

bool Overlay::Stand(const mirror::Glass &at) {
    vr::HmdMatrix34_t pose;
    mirror::Pose(at, pose.m);
    if (vr::VROverlay()->SetOverlayWidthInMeters(overlay_, float(at.width)) ||
        vr::VROverlay()->SetOverlayTransformAbsolute(overlay_, vr::TrackingUniverseStanding, &pose))
        return told_ = View{0, 0}, false;
    told_.at = at, told_.stands = true;
    return true;
}

bool Overlay::Tell(vroutput::Buffer &buffer, const View &view) {
    if (view.u != told_.u || view.v != told_.v) {
        const vr::VRTextureBounds_t bounds = {0, 0, view.u, view.v};
        if (vr::VROverlay()->SetOverlayTextureBounds(overlay_, &bounds)) return told_ = View{0, 0}, false;
        told_.u = view.u, told_.v = view.v;
    }
    if (view.stands && !(told_.stands && Same(told_.at, view.at)) && !Stand(view.at)) return false;
    vr::Texture_t tex = {&buffer.handle, vr::TextureType_SharedTextureHandle, vr::ColorSpace_Gamma};
    if (vr::VROverlay()->SetOverlayTexture(overlay_, &tex)) return told_ = View{0, 0}, false;
    return true;
}

bool Overlay::Show(bool on) {
    if (on == shown_) return true;
    if (on ? vr::VROverlay()->ShowOverlay(overlay_) : vr::VROverlay()->HideOverlay(overlay_)) return false;
    shown_ = on;
    return true;
}

bool Overlay::Clear() {
    told_ = View{0, 0};
    if (vr::VROverlay()->HideOverlay(overlay_)) return false;
    shown_ = false;
    return !vr::VROverlay()->ClearOverlayTexture(overlay_);
}

bool Sheet::Make(const vroutput::Maker &maker, const char *key, const char *name, int order, int w, int h) {
    return overlay_.Make(maker, key, name, order) && out_.Make(maker, key, 3, w, h);
}

void Sheet::Free(const vroutput::Maker &maker) {
    overlay_.Free();
    out_.Free(maker);
    *this = Sheet();
}

vroutput::Buffer &Sheet::Next(const mirror::Glass *at) {
    int pick = 0;
    while (pick == shown_ || pick == before_) ++pick;
    drawing_ = pick;
    view_[pick] = View();
    if (at) view_[pick].at = *at, view_[pick].stands = true;
    glBindFramebuffer(GL_FRAMEBUFFER, out_[pick].fbo);
    return out_[pick];
}

vroutput::Result Sheet::Show(const vroutput::Maker &maker) {
    if (drawing_ < 0) return vroutput::Result::Pending;
    const auto result = vroutput::Check(maker, out_[drawing_]);
    if (result != vroutput::Result::Passed) return result;
    if (!overlay_.Tell(out_[drawing_], view_[drawing_]) || !overlay_.Show(true)) return vroutput::Result::Failed;
    before_ = shown_, shown_ = drawing_, drawing_ = -1;
    return vroutput::Result::Passed;
}

}  // namespace sheet
