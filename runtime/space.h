// framespace with a headset on: the shared space (DESIGN.md). Apps connect on @framespace_app and
// describe their windows' and volumes' content (apps.h, world.h); framespace draws every scene in
// one pass with one depth buffer (meshgpu.h) and shows it over SteamVR's home, under Frametop's
// panels (backend.h).
//
// Its own commands (commands.h), one datagram each on @framespace, answered to the asker ("ok
// ..." or "error WHY"), put model files up as volumes of its own. It draws again only when what's
// shown changed or the head moved, so a still head costs nothing.
#pragma once

#include "quality.h"
#include "../lib/sys/ftsock.h"

#include <string>

namespace space {

struct Ask {
    std::string own = FT_SOCK_SPACE;       // this program's command socket
    std::string apps = FT_SOCK_SPACE_APP;  // ...and the apps'
    std::string hands;                     // headless: where the hands' feed is read from (none when empty)
    std::string handsFrom = "auto";        // the headset's: "auto", "feed" or "steamvr" (handsin.h)
    std::string solids;                    // headless: who's told what's round them, as ft-handview is (solids.h; nobody when empty)
    bool motion = false;                   // synthetic head turns in the headless benchmark
    int bench = 0;                         // headless: time this many pictures at the end (bench.h)
    std::string backend = "sheet";         // how it shows the picture: "sheet" or "projection"
    std::string trace;                     // a file what's drawn is traced in (trace.h; none when empty)
    bool latchStats = false;
    bool demo = false;                     // a scene of three shapes from the start
    int order = 4;        // its picture among the overlays: over a shared room's people (3), under the panels (5-21)
    quality::Request quality;
    double idle = 0;      // exit after this many seconds with no clients (0: stay up)
    double seconds = 0;   // end after this long (0: when told to)
    double status = 0;    // a status line on stdout this often, seconds (0: none)
};

// Runs until `quit`, SteamVR quitting, a signal, or `seconds`. The program's exit status, with a
// line on stderr when it isn't 0.
int Run(const Ask &ask);

}  // namespace space
