// Nonblocking elapsed queries. Retire in frame order and reject a whole disjoint epoch.
#pragma once

#include "quality.h"
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <cstring>

namespace gputime {

class Timer {
public:
    bool Open() {
        const char *ext = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
        if (!ext || !std::strstr(ext, "GL_EXT_disjoint_timer_query")) return false;
        auto gen = reinterpret_cast<PFNGLGENQUERIESEXTPROC>(eglGetProcAddress("glGenQueriesEXT"));
        begin_ = reinterpret_cast<PFNGLBEGINQUERYEXTPROC>(eglGetProcAddress("glBeginQueryEXT"));
        end_ = reinterpret_cast<PFNGLENDQUERYEXTPROC>(eglGetProcAddress("glEndQueryEXT"));
        ready_ = reinterpret_cast<PFNGLGETQUERYOBJECTUIVEXTPROC>(eglGetProcAddress("glGetQueryObjectuivEXT"));
        answer_ = reinterpret_cast<PFNGLGETQUERYOBJECTUI64VEXTPROC>(eglGetProcAddress("glGetQueryObjectui64vEXT"));
        auto info = reinterpret_cast<PFNGLGETQUERYIVEXTPROC>(eglGetProcAddress("glGetQueryivEXT"));
        if (!gen || !begin_ || !end_ || !ready_ || !answer_ || !info) return false;
        GLint bits = 0;
        info(GL_TIME_ELAPSED_EXT, GL_QUERY_COUNTER_BITS_EXT, &bits);
        if (bits < 64) return false;
        gen(kSize, query_);
        return query_[0] != 0;
    }
    void Begin(quality::Picture picture = {}) {
        if (active_ || !query_[0] || used_ == kSize) return;
        CheckEpoch();
        const int next = (first_ + used_) % kSize;
        slots_[next] = {picture, epoch_};
        begin_(GL_TIME_ELAPSED_EXT, query_[next]);
        active_ = true;
    }
    void End() {
        if (active_) end_(GL_TIME_ELAPSED_EXT), active_ = false, ++used_;
    }
    void Tick(quality::Session &session) {
        Read([&](quality::Picture picture, double ms) { session.Timed(picture, ms); });
    }
    template<class Receive>
    void Read(Receive receive) {
        while (used_) {
            GLuint ready = 0;
            ready_(query_[first_], GL_QUERY_RESULT_AVAILABLE_EXT, &ready);
            if (!ready) break;
            GLuint64 ns = 0;
            answer_(query_[first_], GL_QUERY_RESULT_EXT, &ns);
            CheckEpoch();
            const auto slot = slots_[first_];
            first_ = (first_ + 1) % kSize;
            --used_;
            if (slot.epoch != epoch_ || !ns) continue;
            const double ms = ns / 1e6;
            receive(slot.picture, ms);
            total_ += ms, ++count_;
            // A transition draws two faces in one query. Charge its full
            // cost to telemetry, but keep it out of single-face cadence.
            if (slot.picture.overlap) continue;
            usual_ = usual_ > 0 ? usual_ + (ms - usual_) * 0.05 : ms;
        }
    }
    double Take() {
        const double ms = count_ ? total_ / count_ : 0;
        total_ = 0, count_ = 0;
        return ms;
    }
    double usual() const { return usual_; }

private:
    void CheckEpoch() {
        GLint disjoint = 0;
        glGetIntegerv(GL_GPU_DISJOINT_EXT, &disjoint);
        if (disjoint) ++epoch_, usual_ = 0;
    }
    static constexpr int kSize = 4;
    struct Slot { quality::Picture picture; unsigned epoch; };
    Slot slots_[kSize]{};
    GLuint query_[kSize]{};
    int used_ = 0, first_ = 0, count_ = 0;
    unsigned epoch_ = 0;
    bool active_ = false;
    double total_ = 0, usual_ = 0;
    PFNGLBEGINQUERYEXTPROC begin_ = nullptr;
    PFNGLENDQUERYEXTPROC end_ = nullptr;
    PFNGLGETQUERYOBJECTUIVEXTPROC ready_ = nullptr;
    PFNGLGETQUERYOBJECTUI64VEXTPROC answer_ = nullptr;
};
}  // namespace gputime
