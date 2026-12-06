// ft-space with a headset on: the volumes of the shared space (README.md), each a model file's
// body standing in the room, drawn for each eye on a sheet that faces you (volume.h), as an
// overlay SteamVR shows over its home and under Frametop's panels.
//
// It starts empty and waits for commands (commands.h), one datagram each on @ft_space,
// answered to the asker: "ok ..." or "error WHY". A volume is drawn only while it is within 80
// degrees of where your head looks, and drawn again only when your eyes or the volume moved, so
// a still head costs nothing.
#pragma once

#include "../conf/ftsock.h"

#include <string>

namespace space {

struct Ask {
    std::string own = FT_SOCK_SPACE;   // this program's socket
    int side = 768;       // each eye's picture of a volume, pixels a side
    double seconds = 0;   // end after this long (0: when told to)
    double status = 0;    // a status line on stdout this often, seconds (0: none)
};

// Runs until `quit`, SteamVR quitting, a signal, or `seconds`. The program's exit status, with a
// line on stderr when it isn't 0.
int Run(const Ask &ask);

}  // namespace space
