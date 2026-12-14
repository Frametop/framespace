// framespace: the shared space (README.md, DESIGN.md). With a headset on it draws every app's
// windows and volumes together, with depth of their own (space.h). With none it makes a
// picture of a model standing as a volume (picture.h).
#include "../sdk/Sources/CFTSpace/include/ftspace.h"
#include "commands.h"
#include "eyeconsent.h"
#include "bench.h"
#include "headless.h"
#include "picture.h"
#include "space.h"
#include "world.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace {

int Usage() {
    std::fprintf(stderr,
                 "usage: framespace [--backend sheet|projection] [--quality baseline|fitted|uniform|focus|shadow|gaze|inset|inset-head] [--demo] [--debug-inset] [--latch-stats] [--side PX] [--order N] [--seconds S] [--idle S] [--status S] [--socket NAME] [--apps NAME] [--trace FILE] [--hands-from auto|feed|steamvr]\n"
                 "       framespace --headless OUT.png [--quality baseline|fitted|uniform|focus|inset-head] [--demo] [--size PX] [--seconds S] [--idle S] [--socket NAME] [--apps NAME] [--hands DIR] [--solids NAME] [--bench N|--bench-motion N]\n"
                 "       framespace --eye-consent status|steam|shadow|steer|off\n"
                 "       framespace --protocol\n"
                 "       framespace --quality-test\n"
                 "       framespace --snapshot OUT.png MODEL [--away METRES] [--round DEGREES] [--yaw DEGREES] [--scale S] [--size PX]\n");
    return 2;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc == 3 && !std::strcmp(argv[1], "--eye-consent")) return eyeconsent::Command(argv[2]);
    if (argc == 2 && !std::strcmp(argv[1], "--quality-test")) return bench::Chart();
    if (argc == 2 && !std::strcmp(argv[1], "--protocol")) {   // what it speaks: "<FT_PROTO_VERSION> <FT_CAP_* bits>"
        std::printf("%u %u\n", unsigned(FT_PROTO_VERSION), unsigned(world::kCapabilities));
        return 0;
    }
    if (argc == 3 && !std::strcmp(argv[1], "--ready")) {
        char why[256]{};
        fts_conn *c = fts_connect("Launcher", argv[2], why, sizeof why);
        if (!c) return 1;
        fts_disconnect(c);
        return 0;
    }
    space::Ask live;
    spacepicture::Ask picture;
    bool snapshot = false;
    std::string headlessOut;
    int i = 1;
    if (argc >= 3 && !std::strcmp(argv[1], "--headless")) headlessOut = argv[2], i = 3;
    if (argc >= 4 && !std::strcmp(argv[1], "--snapshot")) snapshot = true, picture.out = argv[2], picture.model = argv[3], i = 4;
    for (; i < argc; ++i) {
        const std::string opt = argv[i];
        if (!snapshot && headlessOut.empty() && opt == "--debug-inset") {
            live.quality.debugInset = true;
            continue;
        }
        if (!snapshot && headlessOut.empty() && opt == "--latch-stats") {
            live.latchStats = true;
            continue;
        }
        if (opt == "--demo" && !snapshot) {
            live.demo = true;
            continue;
        }
        if (i + 1 >= argc) return Usage();
        const char *val = argv[++i];
        double n = 0;
        if (!headlessOut.empty() && (opt == "--hands" || opt == "--solids")) {
            (opt == "--hands" ? live.hands : live.solids) = val;
            continue;
        }
        if (!snapshot && (opt == "--socket" || opt == "--apps" || opt == "--backend" || opt == "--trace" || (opt == "--hands-from" && headlessOut.empty()))) {
            (opt == "--socket" ? live.own : opt == "--apps" ? live.apps : opt == "--trace" ? live.trace : opt == "--hands-from" ? live.handsFrom : live.backend) = val;
            continue;
        }
        if (!snapshot && opt == "--quality") {
            if (!live.quality.Parse(val)) return Usage();
            continue;
        }
        if (!spacecmd::Number(val, n)) return Usage();
        if (!snapshot && (opt == "--side" || (opt == "--size" && !headlessOut.empty()))) {
            if (n < 1 || n > 65536 || n != int(n)) return Usage();
            live.quality.side = int(n);
        } else if (!snapshot && opt == "--order" && headlessOut.empty()) live.order = int(n);
        else if ((opt == "--bench" || opt == "--bench-motion") && !headlessOut.empty() && n > 0 && n <= 1000000 && n == int(n))
            live.bench = int(n), live.motion = opt == "--bench-motion";
        else if (!snapshot && opt == "--idle" && n >= 0) live.idle = n;
        else if (!snapshot && opt == "--seconds") live.seconds = n;
        else if (!snapshot && opt == "--status") live.status = n;
        else if (snapshot && opt == "--away") picture.away = n;
        else if (snapshot && opt == "--round") picture.round = n;
        else if (snapshot && opt == "--yaw") picture.yaw = n;
        else if (snapshot && opt == "--scale") picture.scale = n;
        else if (snapshot && opt == "--size") picture.size = int(n);
        else return Usage();
    }
    if (!snapshot && headlessOut.empty()) live.quality.LiveDefault(live.backend == "sheet");
    if (live.quality.debugInset && !quality::Inset(live.quality.mode)) return Usage();
    if (live.latchStats && live.backend != "sheet") return Usage();
    if (quality::Eyes(live.quality.mode) && (!headlessOut.empty() || live.backend != "sheet")) return Usage();
    if (live.quality.mode == quality::Mode::InsetHead && (live.backend != "sheet" || (!headlessOut.empty() && !live.bench))) return Usage();
    if (!headlessOut.empty()) return headless::Run(live, headlessOut);
    return snapshot ? spacepicture::Snapshot(picture) : space::Run(live);
}
