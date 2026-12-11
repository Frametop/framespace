// How long the GPU takes over framespace's pictures (EXT_disjoint_timer_query), for its status
// line. One picture is timed at a time and the answer fetched when it's ready, never waited for.
#pragma once

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include <cstdint>
#include <cstring>

namespace gputime {

class Timer {
public:
    // With the context current. Without the extension it times nothing.
    void Open() {
        const char *ext = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
        if (!ext || !std::strstr(ext, "GL_EXT_disjoint_timer_query")) return;
        gen_ = reinterpret_cast<PFNGLGENQUERIESEXTPROC>(eglGetProcAddress("glGenQueriesEXT"));
        begin_ = reinterpret_cast<PFNGLBEGINQUERYEXTPROC>(eglGetProcAddress("glBeginQueryEXT"));
        end_ = reinterpret_cast<PFNGLENDQUERYEXTPROC>(eglGetProcAddress("glEndQueryEXT"));
        answer_ = reinterpret_cast<PFNGLGETQUERYOBJECTUIVEXTPROC>(eglGetProcAddress("glGetQueryObjectuivEXT"));
        if (gen_ && begin_ && end_ && answer_) gen_(1, &query_);
    }
    // Round a picture's drawing.
    void Begin() {
        if (query_ && state_ == kIdle) begin_(GL_TIME_ELAPSED_EXT, query_), state_ = kTiming;
    }
    void End() {
        if (state_ == kTiming) end_(GL_TIME_ELAPSED_EXT), state_ = kAsked;
    }
    // Often: takes an answer that's in.
    void Tick() {
        if (state_ != kAsked) return;
        GLuint ready = 0, ns = 0;
        answer_(query_, GL_QUERY_RESULT_AVAILABLE_EXT, &ready);
        if (!ready) return;
        answer_(query_, GL_QUERY_RESULT_EXT, &ns);
        total_ += ns / 1e6, ++count_, state_ = kIdle;
        usual_ = usual_ > 0 ? usual_ + (ns / 1e6 - usual_) * 0.05 : ns / 1e6;
    }
    // Milliseconds a picture since the last call (0: none timed).
    double Take() {
        const double ms = count_ ? total_ / count_ : 0;
        total_ = 0, count_ = 0;
        return ms;
    }

    // Milliseconds a picture lately (0: none timed).
    double usual() const { return usual_; }

private:
    enum State { kIdle, kTiming, kAsked };
    PFNGLGENQUERIESEXTPROC gen_ = nullptr;
    PFNGLBEGINQUERYEXTPROC begin_ = nullptr;
    PFNGLENDQUERYEXTPROC end_ = nullptr;
    PFNGLGETQUERYOBJECTUIVEXTPROC answer_ = nullptr;
    GLuint query_ = 0;
    State state_ = kIdle;
    double total_ = 0, usual_ = 0;
    int count_ = 0;
};

}  // namespace gputime
