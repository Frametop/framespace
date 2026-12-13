// A local, per-executable preference for the current login. Processes running
// as the same user are trusted. No coordinates or measurements go in this file.
#pragma once

namespace eyeconsent {
enum class Grant { Off, Shadow, Steer };
inline bool Allows(Grant g, bool steering) {
    return g == Grant::Steer || (!steering && g == Grant::Shadow);
}
Grant Read();
int Command(const char *action);
}
