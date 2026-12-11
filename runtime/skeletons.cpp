// SteamVR's hands for the shared space (skeletons.h).
#include "skeletons.h"

#include <unistd.h>

#include <cstdio>
#include <cstdlib>

namespace skeletons {

std::string Manifest() {
    const char *given = std::getenv("FRAMESPACE_ACTIONS");
    std::string dir = given ? given : "";
    if (dir.empty()) {
        char exe[4096];
        const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
        dir = n > 0 ? std::string(exe, size_t(n)) : std::string(".");
        dir = dir.substr(0, dir.find_last_of('/')) + "/actions";
    }
    return dir + "/framespace_actions.json";
}

bool Skeletons::Open() {
    const std::string manifest = Manifest();
    std::string err;
    if (access(manifest.c_str(), R_OK) != 0) err = "no action manifest at " + manifest;
    if (!err.empty() || !input_.Open(manifest, err)) {
        std::fprintf(stderr, "space: no hands from SteamVR: %s\n", err.c_str());
        return false;
    }
    return true;
}

const handsin::Frame *Skeletons::Read(const vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount], int64_t nowNs) {
    if (!input_.open()) return nullptr;
    feed_.Build(input_.Read(poses, nowNs), uint64_t(nowNs));
    frame_.hands = &feed_.hands(), frame_.size = sizeof feed_.hands(), frame_.gestures = &feed_.gestures();
    return &frame_;
}

}  // namespace skeletons
