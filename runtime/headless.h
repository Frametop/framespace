// framespace with no headset (--headless): the same world, apps and renderer as the live space
// (space.h), seen by a still head at the room's middle, 1.6 m up, looking along -z. Every
// change is drawn to a PNG, both eyes side by side, as SteamVR would get them on the sheet.
// Hands come from files as ft-hands publishes them, in `ask.hands` (none when empty), and what's
// round them is told on `ask.solids` as ft-handview is told it.
// To try apps without a headset, and for the tests.
#pragma once

#include "space.h"

#include <string>

namespace headless {

// Runs until `quit`, a signal or `ask.seconds`; draws to `out` (written whole: a new file
// renamed over it) and prints "drew N" each time. The program's exit status.
int Run(const space::Ask &ask, const std::string &out);

}  // namespace headless
