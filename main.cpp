// ft-space: the shared space (README.md). With a headset on it shows the volumes clients ask
// for, models standing in the room with depth of their own (space.h). With none it makes a
// picture of one (picture.h).
#include "picture.h"
#include "space.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace {

int Usage() {
    std::fprintf(stderr,
                 "usage: ft-space [--side PX] [--seconds S] [--status S] [--socket NAME]\n"
                 "       ft-space --snapshot OUT.png MODEL [--away METRES] [--round DEGREES] [--yaw DEGREES] [--scale S] [--size PX]\n");
    return 2;
}

bool Number(const char *text, double &out) {
    char *end = nullptr;
    out = std::strtod(text, &end);
    return end != text && *end == 0 && std::isfinite(out);
}

}  // namespace

int main(int argc, char **argv) {
    space::Ask live;
    spacepicture::Ask picture;
    bool snapshot = false;
    int i = 1;
    if (argc >= 4 && !std::strcmp(argv[1], "--snapshot")) snapshot = true, picture.out = argv[2], picture.model = argv[3], i = 4;
    for (; i < argc; ++i) {
        const std::string opt = argv[i];
        if (i + 1 >= argc) return Usage();
        const char *val = argv[++i];
        double n = 0;
        if (opt == "--socket" && !snapshot) {
            live.own = val;
            continue;
        }
        if (!Number(val, n)) return Usage();
        if (!snapshot && opt == "--side") live.side = int(n);
        else if (!snapshot && opt == "--seconds") live.seconds = n;
        else if (!snapshot && opt == "--status") live.status = n;
        else if (snapshot && opt == "--away") picture.away = n;
        else if (snapshot && opt == "--round") picture.round = n;
        else if (snapshot && opt == "--yaw") picture.yaw = n;
        else if (snapshot && opt == "--scale") picture.scale = n;
        else if (snapshot && opt == "--size") picture.size = int(n);
        else return Usage();
    }
    return snapshot ? spacepicture::Snapshot(picture) : space::Run(live);
}
