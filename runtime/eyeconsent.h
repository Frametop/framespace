// A local, per-executable preference for the current login. Processes running
// as the same user are trusted. No coordinates or measurements go in this file.
#pragma once

namespace eyeconsent {
// Steam delegates the decision to the headset. Every mode still checks
// SteamVR permission before touching the foveation center.
enum class Grant { Steam, Off, Shadow, Steer };
inline bool Allows(Grant g, bool steering) {
    return g == Grant::Steer || (steering ? g == Grant::Steam : g == Grant::Shadow);
}
Grant Read();
int Command(const char *action);
}
