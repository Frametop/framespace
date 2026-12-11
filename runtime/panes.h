// The overlays SteamVR's laser lands on in the shared space (DESIGN.md, "Input"; where they go
// is paneplan.h's). Each is clear all over, takes SteamVR's laser mouse, and shows only while its
// scene does. The sheet the scenes are drawn on takes no laser.
#pragma once

#include "paneplan.h"

#include <openvr.h>

#include <cstdint>
#include <vector>

namespace panes {

// A pane as it stands in SteamVR.
struct Shown {
    vr::VROverlayHandle_t overlay = vr::k_ulOverlayHandleInvalid;
    paneplan::Pane at;
};

class Panes {
public:
    // Those there should be: shown, moved and hidden to match.
    void Update(const std::vector<paneplan::Pane> &want, int64_t nowNs);
    const std::vector<Shown> &shown() const { return shown_; }
    void Free();

private:
    bool Make(vr::VROverlayHandle_t &overlay);
    void Place(const Shown &s);

    std::vector<Shown> shown_;
    std::vector<vr::VROverlayHandle_t> spare_;   // made, and hidden now
    int made_ = 0;
    bool lasers_ = false;   // they turn SteamVR's laser on with the dashboard closed
    int64_t checkedNs_ = 0;
};

}  // namespace panes
