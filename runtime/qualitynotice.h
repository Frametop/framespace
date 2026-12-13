// Transient messages for a visible FrameSpace app. No gaze coordinates.
#pragma once
#include "quality.h"
#include <string_view>

namespace quality {
enum class Notice { Quiet, Direct, Budget, Disabled, Head, Base, Active };

inline Notice State(const Session &s, bool large, bool tracking) {
    if (s.requested != Mode::Gaze && s.requested != Mode::Focus) return Notice::Quiet;
    if (s.mode != Mode::Focus) return s.retrying() ? Notice::Budget : Notice::Disabled;
    if (!large) return Notice::Direct;
    if (std::string_view(s.pass) != "detail") return Notice::Base;
    if (s.requested == Mode::Gaze && !tracking) return Notice::Head;
    return Notice::Active;
}

// Ignore short handoffs, blinks and temporary loss of the view. Only
// announce recovery after reporting a loss. Avoid reminders at the same state.
class Notices {
public:
    Notice Update(double now, Notice next) {
        if (next != current_ || now - last_ > .75) since_ = now;
        current_ = next;
        last_ = now;
        if (next == Notice::Quiet || next == announced_ || now < allowAt_) return Notice::Quiet;
        const double dwell = next == Notice::Direct ? 8 : next == Notice::Head ? 4 : 2;
        if (now - since_ < dwell) return Notice::Quiet;
        if (next == Notice::Direct && toldDirect_) return Notice::Quiet;
        if (next == Notice::Direct) toldDirect_ = true;
        announced_ = next;
        allowAt_ = now + 10;
        return next;
    }
private:
    Notice current_ = Notice::Quiet, announced_ = Notice::Active;
    double last_ = -1, since_ = 0, allowAt_ = 0;
    bool toldDirect_ = false;
};

class SteamNotices {
public:
    void Tick(double now, const Session &s, bool visible, bool large, bool tracking, int face);
    void Shown(uint32_t id) const;
private:
    Notices notices_;
    double next_ = 0;
    uint32_t id_ = 0;
    bool queued_ = false;
};
} // namespace quality
