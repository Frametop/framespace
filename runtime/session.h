// Identity of a separately launched checkout or installation. Direct server
// launches and the primary install retain the original SteamVR overlay keys.
#pragma once

#include <cstdlib>
#include <string>

namespace session {
inline std::string OverlayKey() {
    const char *suffix = std::getenv("FRAMESPACE_INSTANCE");
    return std::string("frametop.space") + (suffix ? suffix : "");
}
}  // namespace session
