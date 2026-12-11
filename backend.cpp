// How ft-space shows its one shared pass (backend.h).
#include "backend.h"

#include "../avatar/room/billboard.h"
#include "../avatar/view/mirror.h"
#include "../avatar/view/sheet.h"
#include "front.h"
#include "standing.h"

#include <GLES2/gl2ext.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace backend {

namespace {

using sheetplan::kNear;
using sheetplan::kFar;
using sheetplan::Pose;
using avatar::Vec;

Vec Col(const Pose &m, int c) { return {m.m[0][c], m.m[1][c], m.m[2][c]}; }

vr::HmdMatrix34_t Vr(const Pose &p) {
    vr::HmdMatrix34_t r;
    std::memcpy(r.m, p.m, sizeof r.m);
    return r;
}

// GL's 4x4 of the room -> an eye's own space, for an eye at `p` (rotation and place only).
viewmath::Mat4 ViewOf(const Pose &p) {
    viewmath::Mat4 r;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) r.m[j * 4 + i] = p.m[j][i];
    for (int i = 0; i < 3; ++i) r.m[12 + i] = -(p.m[0][i] * p.m[0][3] + p.m[1][i] * p.m[1][3] + p.m[2][i] * p.m[2][3]);
    return r;
}

// A lens from its tangents (top < 0, as GetProjectionRaw gives them), with the top in the
// picture's first row.
viewmath::Mat4 Lens(const float raw[4]) {
    const double l = raw[0], r = raw[1], up = -raw[2], down = raw[3];
    viewmath::Mat4 m;
    for (float &v : m.m) v = 0;
    m.m[0] = float(2 / (r - l));
    m.m[8] = float((r + l) / (r - l));
    m.m[5] = float(-2 / (up + down));          // turned over: the top in the first row
    m.m[9] = float(-(up - down) / (up + down));
    m.m[10] = float(-(kFar + kNear) / (kFar - kNear));
    m.m[14] = float(-2 * kFar * kNear / (kFar - kNear));
    m.m[11] = -1;
    return m;
}

meshgpu::Eye EyeAt(const Pose &pose, const viewmath::Mat4 &clip, int x, int w, int h) {
    meshgpu::Eye e;
    e.clip = clip;
    e.at[0] = pose.m[0][3], e.at[1] = pose.m[1][3], e.at[2] = pose.m[2][3];
    e.x = x, e.y = 0, e.w = w, e.h = h;
    return e;
}

mirror::Glass GlassOf(const sheetplan::Plan &p) {
    mirror::Glass g;
    g.centre = p.centre, g.right = p.right, g.up = p.up, g.out = p.out, g.width = p.width, g.height = p.height;
    return g;
}

}  // namespace

bool Through(const Head &head, const sheetplan::Plan &p, sheetplan::Pixels px, meshgpu::Eye eyes[2]) {
    const mirror::Glass g = GlassOf(p);
    for (int e = 0; e < 2; ++e) {
        const Pose at = sheetplan::EyePose(head, e);
        eyes[e] = EyeAt(at, viewmath::Mat4(), e * px.w, px.w, px.h);
        eyes[e].sees = mirror::Window(g, Col(at, 3), kNear, kFar, eyes[e].clip);
    }
    return eyes[0].sees || eyes[1].sees;
}

bool SheetView(const Head &head, const std::vector<world::Draw> &draws, int side, sheetplan::Plan &p, meshgpu::Eye eyes[2]) {
    p = sheetplan::Place(head, draws);
    if (!p.any) return false;
    sheetplan::Square(p);
    return Through(head, p, {side, side}, eyes);
}

void Light(float out[3]) {
    const Vec l = billboard::Light();
    out[0] = float(l.x), out[1] = float(l.y), out[2] = float(l.z);
}

namespace {

// ---- the sheet ----

constexpr int kSamples = 4;   // a pixel, for smooth edges

// Of the sheet's pixels, those the front has. It isn't smoothed: it's cut off at the hand's
// outline in the middle of what lies on the sheet as well, and an edge's part-covered pixels,
// averaged as they're coded and blended by SteamVR as light, come out dark: a line round the hand.
constexpr int Fronts(int sheet) { return sheet * 3 / 4; }

constexpr int kOverHands = 101;   // over the hands ft-handview draws (100), under the pointer (200)
constexpr double kBlankFor = 1;   // seconds a front with nothing in it stays up: what's there goes and comes as a hand moves

class SheetBackend : public Backend {
public:
    bool Make(const vroutput::Maker &maker, int side, int order) override {
        side_ = side;
        if (!sheet_.Make(maker, "frametop.space", "Frametop space", order, side, side, kSamples, true)) return false;
        if (!front_.Make(maker, "frametop.space.front", "Frametop space", kOverHands, Fronts(side), Fronts(side), 1, true)) return false;
        std::printf("edges %s\n", sheet_.smooth() ? "smoothed" : "not smoothed");
        for (const vr::VROverlayHandle_t o : {sheet_.handle(), sheet_.spare(), front_.handle(), front_.spare()}) {
            // an edge's pixels, part covered, come out darkened by how much: as they're meant to be laid over the room
            vr::VROverlay()->SetOverlayFlag(o, vr::VROverlayFlags_IsPremultiplied, true);
            // It takes no laser (panes.h do), but the 3D mouse tests its ray against every overlay,
            // this one included: with a mouse scale this flat, SteamVR finds next to nothing to hit.
            const vr::HmdVector2_t flat = {{1, 0.0001f}};
            vr::VROverlay()->SetOverlayMouseScale(o, &flat);
        }
        return true;
    }
    void Free(const vroutput::Maker &maker) override { sheet_.Free(maker), front_.Free(maker); }

    bool Draw(const Picture &p, const meshgpu::Renderer &r, const vroutput::Maker &maker) override {
        owes_ = false;
        if (!standing_.Stand(p.head, p.draws, side_, p.seconds)) return Hide(), false;
        meshgpu::Eye eyes[2];
        if (!Through(p.head, standing_.plan(), standing_.px(), eyes)) return Hide(), false;
        const mirror::Glass g = GlassOf(standing_.plan());
        float light[3];
        Light(light);
        vroutput::Buffer &into = sheet_.Next(&g, standing_.px().w, standing_.px().h);
        r.Draw(p.draws, eyes, 2, light);
        Done(maker, into);
        Front(p, g, r, light, maker);
        return true;
    }
    bool Show(const vroutput::Maker &maker) override {
        front_.Show(maker);
        return sheet_.Show(maker);
    }
    void Hide() override { sheet_.Hide(), front_.Hide(); }
    sheetplan::Pixels size() const override { return standing_.px(); }
    bool drawing() const override { return sheet_.drawing(); }
    bool visible() const override { return sheet_.visible(); }
    bool owes() const override { return owes_; }
    bool front() const override { return front_.visible() && !blank_; }
    int stood() const override { return standing_.times(); }

private:
    // What's in front of the hands.
    void Front(const Picture &p, const mirror::Glass &g, const meshgpu::Renderer &r, const float light[3], const vroutput::Maker &maker) {
        const bool some = !p.front.empty() && !p.hands.empty(), up = front_.visible() || front_.drawing();
        if (front_.drawing()) return void(owes_ = some || !blank_);
        if (!some && (!up || blank_)) {
            if (front_.visible() && p.seconds - blankAt_ > kBlankFor) front_.Hide();
            return;
        }
        const sheetplan::Pixels px{Fronts(standing_.px().w), Fronts(standing_.px().h)};
        meshgpu::Eye eyes[2];
        if (!Through(p.head, standing_.plan(), px, eyes)) return;
        vroutput::Buffer &into = front_.Next(&g, px.w, px.h);
        r.Front(p.front, eyes, 2, light, p.hands, front::kNearer);
        Done(maker, into);
        blank_ = !some;
        if (blank_) blankAt_ = p.seconds;
    }
    void Done(const vroutput::Maker &maker, vroutput::Buffer &into) {
        static const GLenum depth = GL_DEPTH_ATTACHMENT;   // not kept: it would be written out of the tiles for nothing
        if (discard_) discard_(GL_FRAMEBUFFER, 1, &depth);
        vroutput::Fence(maker, into);
    }

    sheet::Sheet sheet_, front_;
    standing::Standing standing_;
    int side_ = 0;
    bool owes_ = false, blank_ = true;   // there's a front to draw yet; nothing's in the one last drawn
    double blankAt_ = 0;
    PFNGLDISCARDFRAMEBUFFEREXTPROC discard_ = reinterpret_cast<PFNGLDISCARDFRAMEBUFFEREXTPROC>(eglGetProcAddress("glDiscardFramebufferEXT"));
};

// ---- the projection layer ----

class ProjectionBackend : public Backend {
public:
    bool Make(const vroutput::Maker &maker, int side, int order) override {
        side_ = side;
        for (int e = 0; e < 2; ++e) {
            const std::string key = "frametop.space.eye" + std::to_string(e);
            if (vr::VROverlay()->CreateOverlay(key.c_str(), "Frametop space", &overlay_[e]) != vr::VROverlayError_None)
                return std::fprintf(stderr, "%s: can't create the overlay %s (already running?)\n", maker.who, key.c_str()), false;
            const vr::VRTextureBounds_t half = {e ? 0.5f : 0.f, 0, e ? 1.f : 0.5f, 1};
            vr::VROverlay()->SetOverlayTextureBounds(overlay_[e], &half);
        }
        for (auto o : overlay_) vr::VROverlay()->SetOverlaySortOrder(o, uint32_t(order));
        glGenRenderbuffers(1, &depth_);
        glBindRenderbuffer(GL_RENDERBUFFER, depth_);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8_OES, 2 * side, side);
        for (vroutput::Buffer &b : out_) {
            if (!vroutput::Make(maker, 2 * side, side, b)) return false;
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return std::fprintf(stderr, "%s: no depth for the projection's buffers\n", maker.who), false;
        }
        return true;
    }
    void Free(const vroutput::Maker &maker) override {
        for (auto &o : overlay_)
            if (o != vr::k_ulOverlayHandleInvalid) vr::VROverlay()->DestroyOverlay(o), o = vr::k_ulOverlayHandleInvalid;
        for (vroutput::Buffer &b : out_) vroutput::Free(maker, b);
        if (depth_) glDeleteRenderbuffers(1, &depth_), depth_ = 0;
    }

    bool Draw(const Picture &p, const meshgpu::Renderer &r, const vroutput::Maker &maker) override {
        const Head &head = p.head;
        if (p.draws.empty()) return Hide(), false;
        int pick = 0;
        while (pick == shown_ || pick == before_) ++pick;
        drawing_ = pick;
        meshgpu::Eye eyes[2];
        for (int e = 0; e < 2; ++e) {
            const Pose at = sheetplan::EyePose(head, e);
            eyeAt_[pick][e] = Vr(at);
            raw_[pick][e] = vr::VROverlayProjection_t{head.raw[e][0], head.raw[e][1], head.raw[e][2], head.raw[e][3]};
            eyes[e] = EyeAt(at, viewmath::Mul(Lens(head.raw[e]), ViewOf(at)), e * side_, side_, side_);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, out_[pick].fbo);
        float light[3];
        Light(light);
        r.Draw(p.draws, eyes, 2, light);
        vroutput::Fence(maker, out_[pick]);
        return true;
    }

    bool Show(const vroutput::Maker &maker) override {
        if (drawing_ < 0 || !vroutput::Passed(maker, out_[drawing_])) return false;
        vr::Texture_t tex = {&out_[drawing_].handle, vr::TextureType_SharedTextureHandle, vr::ColorSpace_Gamma};
        for (int e = 0; e < 2; ++e) {
            vr::VROverlay()->SetOverlayTransformProjection(overlay_[e], vr::TrackingUniverseStanding, &eyeAt_[drawing_][e], &raw_[drawing_][e], vr::EVREye(e));
            vr::VROverlay()->SetOverlayTexture(overlay_[e], &tex);
        }
        before_ = shown_, shown_ = drawing_, drawing_ = -1;
        if (!visible_)
            for (auto o : overlay_) vr::VROverlay()->ShowOverlay(o);
        visible_ = true;
        return true;
    }
    void Hide() override {
        if (visible_)
            for (auto o : overlay_) vr::VROverlay()->HideOverlay(o);
        visible_ = false;
    }
    sheetplan::Pixels size() const override { return {side_, side_}; }
    bool drawing() const override { return drawing_ >= 0; }
    bool visible() const override { return visible_; }

private:
    vr::VROverlayHandle_t overlay_[2] = {vr::k_ulOverlayHandleInvalid, vr::k_ulOverlayHandleInvalid};
    vroutput::Buffer out_[3];
    vr::HmdMatrix34_t eyeAt_[3][2];
    vr::VROverlayProjection_t raw_[3][2];
    GLuint depth_ = 0;
    int side_ = 0, shown_ = -1, before_ = -1, drawing_ = -1;
    bool visible_ = false;
};

}  // namespace

std::unique_ptr<Backend> Make(const std::string &name) {
    if (name == "sheet") return std::make_unique<SheetBackend>();
    if (name == "projection") return std::make_unique<ProjectionBackend>();
    return nullptr;
}

}  // namespace backend
