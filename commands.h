// ft-space's commands (README.md), one datagram each on @ft_space: what a line asks for, read
// and checked before anything is done with it. No GPU, SteamVR or files here (the tests use it).
//
//   add NAME PATH                     the model file at PATH as a volume called NAME, in front of you
//   move NAME X Y Z [YAW [SCALE]]     where it stands: metres in the room, degrees, its size
//   front NAME                        in front of you again
//   remove NAME
//   list                              each volume, a line each
//   state                             the last status line
//   quit
#pragma once

#include "volume.h"

#include <string>

namespace spacecmd {

extern const char *const kUsage;   // the commands, for an answer to one that isn't

struct Command {
    enum Kind { kBad, kAdd, kMove, kFront, kRemove, kList, kState, kQuit } kind = kBad;
    std::string name;    // the volume's: what modelfile::NameOk allows
    std::string path;    // add: the model file, the rest of the line
    volume::Vec at;      // move
    double yaw = 0;      // move, radians (given in degrees)
    double scale = 1;    // move
    bool hasYaw = false, hasScale = false;   // move: given, else the volume keeps its own
    std::string why;     // kBad: what is wrong with the line
};

// A whole token that is a finite number (a command's or ft-space's options').
bool Number(const std::string &token, double &out);

// One line, without its trailing newline and spaces. A number is a whole token that is a
// finite number; where it is in the room and how big are checked against volume::Valid where
// they are used, with the volume's own yaw and scale.
Command Parse(const std::string &line);

}  // namespace spacecmd
