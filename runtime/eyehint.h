// Suggest SteamVR's eye calibration once per run of its eye tracker. The
// tracker's own calibration lasts until it restarts; uncalibrated, one wearer's
// gaze missed by about 3 degrees (fs-gazecheck), enough to see the detail edge.
// FrameSpace never calibrates or offsets gaze itself. Only the tracker's
// process id and start time are kept, in the runtime directory.
#pragma once
#include <string>

namespace eyehint {
// SteamVR's eye tracker run as "pid:start", or "" when none is running.
std::string TrackerRun();
// Where the last hinted run is kept ($XDG_RUNTIME_DIR, cleared at logout);
// "" without one, which hints once per server run instead.
std::string Path();
// Whether `run` still needs the hint. An unreadable record needs it.
bool Due(const std::string &run, const std::string &path);
void Mark(const std::string &run, const std::string &path);

// Tracking must hold this long before the hint, so a blink or a handoff
// doesn't trigger it. Pure: the caller supplies the clock.
class Wait {
public:
    bool Ready(double now, bool tracking) {
        if (!tracking) since_ = -1;
        else if (since_ < 0) since_ = now;
        return tracking && now - since_ >= 3;
    }
private:
    double since_ = -1;
};
} // namespace eyehint
