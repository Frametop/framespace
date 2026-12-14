// How framespace shows its one shared pass (backend.h).
#include "session.h"
#include "gaze.h"
#include "backend.h"
#include "latch.h"

#include "../lib/draw/billboard.h"
#include "../lib/draw/mirror.h"
#include "standing.h"
#include "foveation_pass.h"
#include "insetlayer.h"
#include "twosheets.h"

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

bool Through(const Head &head, const mirror::Glass &g, sheetplan::Pixels px, meshgpu::Eye eyes[2]) {
    for (int e = 0; e < 2; ++e) {
        const Pose at = sheetplan::EyePose(head, e);
        eyes[e] = EyeAt(at, viewmath::Mat4(), e * px.w, px.w, px.h);
        eyes[e].sees = mirror::Window(g, Col(at, 3), kNear, kFar, eyes[e].clip);
    }
    return eyes[0].sees || eyes[1].sees;
}

}  // namespace

bool Through(const Head &head, const sheetplan::Plan &p, sheetplan::Pixels px, meshgpu::Eye eyes[2]) { return Through(head, GlassOf(p), px, eyes); }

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

// Only flat, world-fixed screens. Frametop numbers its desktop displays from
// one, without gaps. No matching overlay is normal on a stock Frame.
std::vector<screenfit::Screen> Screens() {
    std::vector<screenfit::Screen> found;
    auto *o = vr::VROverlay();
    for (int i = 1; i <= 24; ++i) {
        const std::string key = "frametop.screen." + std::to_string(i);
        vr::VROverlayHandle_t id;
        if (o->FindOverlay(key.c_str(), &id) != vr::VROverlayError_None) break;
        vr::ETrackingUniverseOrigin origin;
        vr::HmdMatrix34_t m;
        vr::HmdVector2_t scale;
        float width, curve;
        if (!o->IsOverlayVisible(id) || o->GetOverlayTransformAbsolute(id, &origin, &m) || origin != vr::TrackingUniverseStanding ||
            o->GetOverlayCurvature(id, &curve) || curve != 0 || o->GetOverlayWidthInMeters(id, &width) || !(width > 0) ||
            o->GetOverlayMouseScale(id, &scale) || !(scale.v[0] > 0 && scale.v[1] > 0)) continue;
        auto col = [&](int c) { return Vec{m.m[0][c], m.m[1][c], m.m[2][c]}; };
        found.push_back({col(3), col(0), col(1), col(2), width, width * scale.v[1] / scale.v[0]});
    }
    return found;
}

class SheetBackend : public Backend {
public:
    SheetBackend(quality::Session &trial, gaze::Control *eyes, latch::Observer *observer) : observer_(observer), eyes_(eyes), trial_(trial), standing_(trial.mode != quality::Mode::Baseline) {}
    bool Make(const vroutput::Maker &maker, int side, int order) override {
        // Keep the pair below Frametop's hands (100). Equal sort keys let
        // a displaced inset draw before the base and occlude it at the rim.
        if (trial_.inset()) order = std::min(order, 98);
        auto make = [&] { return sheet_.Make(maker, session::OverlayKey().c_str(), "Frametop space", order, trial_.cap, kSamples); };
        if (side > 2048) {
            const auto extra = trial_.mode == quality::Mode::Focus ? focus::Pass::bytes : 0;
            auto prepare = [&] {
                if (!sheet_.Admit(side, kSamples, extra) || !make() || !sheet_.Verified(side, kSamples, extra)) return false;
                if (extra) {
                    focus_ = std::make_unique<focus::Pass>();
                    if (!focus_->Make()) return false;
                }
                return sheet_.Probe(maker, session::OverlayKey());
            };
            if (!prepare()) {
                focus_.reset();
                sheet_.Free(maker);
                trial_.Lower("large pool unavailable");
                if (!make()) return false;
            }
        } else if (!make()) return false;
        if (trial_.inset()) {
            inset_ = std::make_unique<inset::Layer>();
            if (!sheet_.Admit(side,kSamples,inset::Layer::bytes) ||
                !sheet_.Verified(side,kSamples,inset::Layer::bytes) ||
                !inset_->Make(maker,session::OverlayKey(),order + 1)) {
                inset_->Free(maker);
                inset_.reset();
                trial_.Lower("inset unavailable");
                while (glGetError() != GL_NO_ERROR) {}
            }
        }
        std::printf("edges %s\n", sheet_.smooth() ? "smoothed" : "not smoothed");
        for (const vr::VROverlayHandle_t o : {sheet_.handle(0), sheet_.handle(1)}) {
            // an edge's pixels, part covered, come out darkened by how much: as they're meant to be laid over the room
            vr::VROverlay()->SetOverlayFlag(o, vr::VROverlayFlags_IsPremultiplied, true);
            // It takes no laser (panes.h do), but the 3D mouse tests its ray against every overlay,
            // this one included: with a mouse scale this flat, SteamVR finds next to nothing to hit.
            const vr::HmdVector2_t flat = {{1, 0.0001f}};
            vr::VROverlay()->SetOverlayMouseScale(o, &flat);
        }
        return true;
    }
    void Free(const vroutput::Maker &maker) override {
        if (inset_) inset_->Free(maker);
        inset_.reset();
        focus_.reset();
        sheet_.Free(maker);
    }

    bool ScreensChanged(double now) override {
        if (now < checkAt_) return false;
        checkAt_ = now + 0.1;
        auto next = Screens();
        auto same = [](const screenfit::Screen &a, const screenfit::Screen &b) {
            return (a.centre - b.centre).norm() < 0.001 && (a.right - b.right).norm() < 0.001 &&
                   (a.up - b.up).norm() < 0.001 && a.width == b.width && a.height == b.height;
        };
        if (std::equal(next.begin(), next.end(), screens_.begin(), screens_.end(), same)) return false;
        screens_.swap(next);
        return true;
    }

    bool Draw(const Picture &p, const meshgpu::Renderer &r, const vroutput::Maker &maker) override {
        if (!sheet_.changing()) {
            trial_.pending = false;
            if (!standing_.Stand(p.head, p.draws, trial_.cap, p.seconds, screens_, p.scenes)) return Hide(), false;
            trial_.wake = standing_.wake();
            trial_.arm = standing_.arm(), trial_.recovered = standing_.recoveries();
        }
        const auto &plan = standing_.plan();
        trial_.density = standing_.px().w * (sheetplan::Look(p.head).between - plan.centre).dot(plan.out) / plan.width;
        const twosheets::Place to{GlassOf(standing_.plan()), standing_.px().w, standing_.px().h};
        const twosheets::Place *still = sheet_.Still(to);
        meshgpu::Eye next[2], old[2];
        if (!Through(p.head, to.at, {to.w, to.h}, next)) return Hide(), false;
        if (still && !Through(p.head, still->at, {still->w, still->h}, old)) {
            // The old plane is now behind both eyes.
            sheet_.Hide();
            still = nullptr;
        }
        if (!sheet_.Reserve(to)) {
            trial_.wake = std::max(p.seconds + .001, sheet_.retry());
            return false;
        }
        const int side = std::max(to.w,to.h);
        if (trial_.inset()) trial_.insetUseful = inset::Useful(p.head,plan,to.w);
        trial_.Begin(still || sheet_.changing(), side > 2048 || trial_.Split(side));
        if (eyes_) eyes_->Begin(p.seconds);
        incoming_ = still ? 1-sheet_.face() : sheet_.face();
        const bool detail = trial_.Detail(still != nullptr);
        passes_[incoming_] = One(to, next, p, r, detail, true);
        if (still) passes_[sheet_.face()] = One(*still, old, p, r, detail, false);
        if (still && std::string_view(passes_[incoming_]) == "base") trial_.pending = true;
        if (inset_ && trial_.inset()) {
            if (!inset_->Draw(p,r,plan,to.w,eyes_,trial_)) trial_.Lower("inset draw failed");
        }
        // Leave the multisample target before fencing its resolved image.
        // End the timer in this same batch, before the fence flushes it.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        p.gpu.End();
        sheet_.Submit(maker);
        return true;
    }
    vroutput::Result Show(const vroutput::Maker &maker) override {
        if (failed_) return vroutput::Result::Failed;
        const int previous = sheet_.face();
        const auto result = sheet_.Show(maker);
        if (result == vroutput::Result::Passed || previous != sheet_.face()) {
            trial_.pass = passes_[sheet_.face()];
            trial_.incomingVisible = sheet_.face() == incoming_;
        }
        if (inset_ && result == vroutput::Result::Passed && !inset_->Publish(trial_,eyes_)) {
            inset_->Hide();
            trial_.Lower("inset submission failed");
        }
        if (observer_ && result != vroutput::Result::Failed && sheet_.visible() &&
            (previous != sheet_.face() || result == vroutput::Result::Passed)) {
            observer_->Submit({sheet_.handle(sheet_.face()),sheet_.texture(),trial_.last.id,
                               trial_.cap,!inset_ && std::string_view(trial_.pass) == "detail",
                               trial_.last.overlap ? 0 : trial_.deadline, 0,
                               !inset_ && eyes_ && trial_.incomingVisible && std::string_view(trial_.pass) == "detail"
                                   ? eyes_->GapStart() : 0});
        }
        if (sheet_.retry() > lastRetry_) {
            lastRetry_ = sheet_.retry();
            trial_.Lower("spare overlay rejected");
            trial_.wake = lastRetry_;
        }
        return result;
    }
    void Hide() override {
        if (observer_) observer_->Hide();
        if (inset_) inset_->Hide();
        trial_.wake = std::numeric_limits<double>::infinity();
        sheet_.Hide();
    }
    sheetplan::Pixels size() const override { return standing_.px(); }
    bool drawing() const override { return sheet_.drawing(); }
    bool visible() const override { return sheet_.visible(); }
    std::string DetailStatus() const override { return inset_ ? inset_->Status() : ""; }
    const sheetplan::Plan *detail() const override { return inset_ ? inset_->shown() : nullptr; }
    int stood() const override { return standing_.times(); }
    int face() const override { return sheet_.face(); }
    bool changing() const override { return sheet_.changing(); }
    double Longest() override { return sheet_.Longest(); }
    const sheetplan::Plan *plan() const override { return standing_.plan().any ? &standing_.plan() : nullptr; }

private:
    const char *One(const twosheets::Place &at, const meshgpu::Eye eyes[2], const Picture &p,
                    const meshgpu::Renderer &r, bool detail, bool incoming) {
        float light[3];
        Light(light);
        sheet_.Next(at);
        p.gpu.Begin(trial_.last);   // the second view continues the same query
        const int side = std::max(at.w,at.h);
        if (focus_ && (side > quality::kDirectSide || trial_.Split(side))) {
            auto forward = detail ? focus::Target(p.head, p.draws) : Vec{};
            if (detail && eyes[0].sees && eyes[1].sees) {
                const auto original = forward;
                forward = focus::OnSheet(p.head,p.draws,eyes[0].clip,eyes[1].clip,
                                         at.w,at.h,forward,at.at.centre);
                if ((forward-original).norm() > 1e-6) ++trial_.recentered;
            }
            focus::Centres point(forward);
            if (detail && eyes_ && eyes[0].sees && eyes[1].sees) {
                const gaze::View view{p.head,{eyes[0].clip,eyes[1].clip},at.w,at.h,forward};
                point = incoming ? eyes_->Choose(view,p.draws) : eyes_->Outgoing(view);
            }
            if (focus_->Draw(sheet_.composite(), r, p.draws, eyes, light, detail ? &point : nullptr)) {
                const bool fine = focus_->pairs > trial_.pairs;
                trial_.textPairs = focus_->textPairs;
                trial_.pairs = focus_->pairs, trial_.baseOnly = focus_->baseOnly;
                if (trial_.last.overlap) ++(fine ? trial_.overlapDetail : trial_.overlapBase);
                return fine ? "detail" : "base";
            }
            // Replace a failed resolve in full before the one shared fence.
            trial_.Lower("focus draw failed");
            focus_.reset();
            sheet_.Direct();
            r.Draw(p.draws, eyes, 2, light);
            failed_ = glGetError() != GL_NO_ERROR;
            return "direct";
        }
        r.Draw(p.draws, eyes, 2, light);
        static const GLenum depth = GL_DEPTH_ATTACHMENT;   // not kept: it would be written out of the tiles for nothing
        if (discard_) discard_(GL_FRAMEBUFFER, 1, &depth);
        return "direct";
    }

    int incoming_ = 0;
    const char *passes_[2] = {"direct","direct"};
    std::unique_ptr<focus::Pass> focus_;
    std::unique_ptr<inset::Layer> inset_;
    bool failed_ = false;
    double lastRetry_ = 0;
    latch::Observer *observer_;
    gaze::Control *eyes_;
    quality::Session &trial_;
    twosheets::Sheet sheet_;
    standing::Standing standing_;
    std::vector<screenfit::Screen> screens_;
    double checkAt_ = 0;
    PFNGLDISCARDFRAMEBUFFEREXTPROC discard_ = reinterpret_cast<PFNGLDISCARDFRAMEBUFFEREXTPROC>(eglGetProcAddress("glDiscardFramebufferEXT"));
};

// ---- the projection layer ----

class ProjectionBackend : public Backend {
public:
    bool Make(const vroutput::Maker &maker, int side, int order) override {
        side_ = side;
        for (int e = 0; e < 2; ++e) {
            const std::string key = session::OverlayKey() + ".eye" + std::to_string(e);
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
        p.gpu.Begin();
        r.Draw(p.draws, eyes, 2, light);
        p.gpu.End();
        vroutput::Fence(maker, out_[pick]);
        return true;
    }

    vroutput::Result Show(const vroutput::Maker &maker) override {
        if (drawing_ < 0) return vroutput::Result::Pending;
        const auto result = vroutput::Check(maker, out_[drawing_]);
        if (result != vroutput::Result::Passed) return result;
        vr::Texture_t tex = {&out_[drawing_].handle, vr::TextureType_SharedTextureHandle, vr::ColorSpace_Gamma};
        for (int e = 0; e < 2; ++e) {
            vr::VROverlay()->SetOverlayTransformProjection(overlay_[e], vr::TrackingUniverseStanding, &eyeAt_[drawing_][e], &raw_[drawing_][e], vr::EVREye(e));
            vr::VROverlay()->SetOverlayTexture(overlay_[e], &tex);
        }
        before_ = shown_, shown_ = drawing_, drawing_ = -1;
        if (!visible_)
            for (auto o : overlay_) vr::VROverlay()->ShowOverlay(o);
        visible_ = true;
        return vroutput::Result::Passed;
    }
    void Hide() override {
        if (visible_)
            for (auto o : overlay_) vr::VROverlay()->HideOverlay(o);
        visible_ = false;
        drawing_ = -1;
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

std::unique_ptr<Backend> Make(const std::string &name, quality::Session &trial, gaze::Control *eyes, latch::Observer *observer) {
    if (name == "sheet") return std::make_unique<SheetBackend>(trial, eyes, observer);
    if (name == "projection") return std::make_unique<ProjectionBackend>();
    return nullptr;
}

}  // namespace backend
