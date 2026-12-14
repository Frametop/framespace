#include "insetlayer.h"
#include "gaze.h"
#include "changeover.h"
#include <chrono>
#include <cstdio>

namespace inset {
namespace {
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
}

bool Layer::Make(const vroutput::Maker &maker, const std::string &key, int order) {
    if (!pass_.Make()) return false;
    auto *api = vr::VROverlay();
    const vr::HmdVector2_t flat = {{1, .0001f}};
    for (int i : {0,1}) {
        auto &s = slots_[i];
        const auto name = key + ".inset" + std::to_string(i);
        if (!s.overlay.Make(maker,name.c_str(),"FrameSpace detail",order)) return false;
        const auto id = s.overlay.handle();
        uint32_t actual = 0;
        if (api->GetOverlaySortOrder(id,&actual) || actual != uint32_t(order) ||
            api->SetOverlayFlag(id,vr::VROverlayFlags_SideBySide_Parallel,true) ||
            api->SetOverlayFlag(id,vr::VROverlayFlags_IsPremultiplied,false) ||
            api->SetOverlayMouseScale(id,&flat)) return false;
        for (auto &b : s.buffer) if (!vroutput::Make(maker,2*width,height,b)) return false;
    }
    std::printf("space: stereo inset %dx%d per eye, %dx samples\n",width,height,pass_.samples);
    return true;
}

void Layer::Free(const vroutput::Maker &maker) {
    for (auto &s : slots_) {
        s.overlay.Free();
        for (auto &b : s.buffer) vroutput::Free(maker,b);
    }
}

void Layer::Retire(int index) {
    auto &s = slots_[index];
    if (!s.overlay.Show(false)) s.overlay.Free();
    s.available = Now()+changeover::kTaken;
}

void Layer::Hide() {
    if (active_ >= 0) Retire(active_);
    active_ = pending_ = -1;
    shown_ = next_ = {};
    steered_ = false;
}

std::string Layer::Status() const {
    using std::to_string;
    return ", inset skips compact/outside/guard/busy/unseen/lost/overlap/behind " +
           to_string(skips_.compact)+"/"+to_string(skips_.outside)+"/"+to_string(skips_.guard)+"/"+
           to_string(skips_.busy)+"/"+to_string(skips_.unseen)+"/"+to_string(skips_.lost)+"/"+to_string(skips_.overlap)+"/"+to_string(skips_.behind) +
           fixations_.Status();
}

bool Layer::Draw(const backend::Picture &p, const meshgpu::Renderer &renderer, const Plan &base,
                 int baseWidth, gaze::Control *eyes, quality::Session &trial) {
    pending_ = -1;
    // Keep detail through a base handoff, planned on the incoming sheet.
    // After two late pictures in one handoff shed it, as the focus renderer does.
    if (trial.last.overlap && !trial.Detail(true)) {
        ++skips_.overlap;
        trial.pending = true;
        return true;
    }
    const bool steering = eyes && eyes->tracking();
    const auto mean = eyes ? eyes->InsetRays() : Forward();
    const Depth fixation = Fixation(p.head,base,mean,p.draws);
    const auto rays = gaze::Converge(p.head,mean,fixation.metres);
    if (steering) fixations_.Add(fixation,mean,rays);
    const Plan previous = steered_ == steering ? shown_ : Plan{};
    next_ = Choose(p.head,base,baseWidth,rays,previous,&skips_,fixation);
    // A second large glance can arrive before the spare is reusable.
    // Keep steering inside the current window if it still has room.
    if (active_ >= 0 && previous.any && next_.any && slots_[1-active_].available > p.seconds &&
        (next_.centre-previous.centre).norm() > 1e-7 && Covers(p.head,previous,rays,3)) {
        trial.wake = std::min(trial.wake,slots_[1-active_].available);
        next_ = previous;
    }
    steered_ = steering;
    if (eyes) eyes->InsetPlan(p.head,next_,rays,fixation.metres);
    if (!next_.any) return true;
    const bool reuse = active_ >= 0 && (next_.centre-shown_.centre).norm() < 1e-7 &&
                       std::abs(next_.width-shown_.width) < 1e-7 && (next_.out-shown_.out).norm() < 1e-7;
    const int index = reuse ? active_ : active_ >= 0 ? 1-active_ : int(slots_[1].available < slots_[0].available);
    auto &s = slots_[index];
    if (!reuse) {
        // Never move a visible overlay. After a fast reversal keep the
        // complete base until the hidden handle has retired.
        if (s.available > p.seconds) {
            ++skips_.busy;
            trial.wake = std::min(trial.wake,s.available);
            return true;
        }
        if (!s.overlay.Stand({next_.centre,next_.right,next_.up,next_.out,next_.width,next_.height})) return false;
    }
    meshgpu::Eye views[2];
    if (!backend::Through(p.head,next_,{width,height},views) || !views[0].sees || !views[1].sees) {
        ++skips_.unseen;
        return true;
    }
    pick_ = 0;
    while (pick_ == s.current || pick_ == s.prior) ++pick_;
    float light[3];
    backend::Light(light);
    if (!pass_.Draw(s.buffer[pick_].fbo,renderer,p.draws,views,light,{p.head,next_,rays},trial.debugInset)) return false;
    pending_ = index;
    density_ = int(std::round(Density(p.head,next_,rays)));
    return true;
}

bool Layer::Publish(quality::Session &trial, const gaze::Control *eyes) {
    trial.insetDensity = 0;
    if (pending_ < 0 || !trial.inset()) return Hide(), true;
    if (steered_ && (!eyes || !eyes->tracking())) {
        ++skips_.lost;
        return Hide(), true;
    }
    auto &s = slots_[pending_];
    if (!s.overlay.Tell(s.buffer[pick_],{}) || !s.overlay.Show(true)) return false;
    s.prior = s.current;
    s.current = pick_;
    if (active_ >= 0 && active_ != pending_) {
        Retire(active_);
        ++trial.recentered;
    }
    active_ = pending_;
    pending_ = -1;
    shown_ = next_;
    trial.pass = "detail";
    trial.insetDensity = density_;
    ++trial.pairs;
    return true;
}
} // namespace inset
