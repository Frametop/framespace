// A picture of a volume with no headset on: a model file's body standing in the room's middle,
// drawn on its sheet (volume.h) for a pair of eyes standing in front of it, both eyes' views
// side by side as SteamVR gets them, clear where no model is. To check by eye what a volume
// looks like, and for the tests.
#pragma once

#include <string>

namespace spacepicture {

struct Ask {
    std::string out, model;
    double away = 1.5;    // the eyes stand this far from it, metres
    double round = 0;     // ...and this far round it from straight in front, degrees
    double yaw = 0;       // it is turned this far, degrees (0: facing -z, toward the eyes)
    double scale = 1;     // ...and this times its own size
    int size = 512;       // an eye's view, pixels a side
};

// The program's exit status, with a line on stderr when it isn't 0.
int Snapshot(const Ask &ask);

}  // namespace spacepicture
