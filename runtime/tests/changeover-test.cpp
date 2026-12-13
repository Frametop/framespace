// How framespace's sheet changes places (runtime/changeover.h): what's seen goes on being drawn until
// the other face takes over, no moment is without one, and no buffer is drawn in while a face
// SteamVR shows may still be read from it. No SteamVR.
#include "../changeover.h"

#include <cstdio>

using changeover::Changeover;

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

int main() {
    Changeover steady;
    int last[changeover::kBuffers] = {};
    bool rested = true;
    for (int i = 1; i <= 100; ++i) {
        const int b = steady.Next(0);
        rested = rested && (!last[b] || i - last[b] >= changeover::kBuffers);
        last[b] = i;
        steady.Up(0, i / 90.0);
    }
    check("a steady sheet uses every spare buffer before redrawing one", rested);
    Changeover c;
    check("nothing yet", !c.changing() && !c.drawing() && c.seen() == 0);
    c.Next(0), c.Up(0, 0);
    check("one face, still", !c.changing() && c.face(0).shown >= 0);

    // pictures every 11 ms, finished 4 ms later; elsewhere wanted at 0.1 s
    bool wanted = false, apart = true, fresh = true, both = true;
    double took = -1, went = -1, seenAt = 0;
    const int was = c.seen();
    for (int i = 0; i < 300; ++i) {
        const double now = i * 0.001;
        if (i % 11 == 4)
            for (int f = 0; f < 2; ++f)
                if (c.face(f).drawing >= 0) {
                    c.Up(f, now);
                    if (f == c.seen()) seenAt = now;
                }
        if (c.TakesOver(now)) took = now, both = both && c.face(c.other()).shown >= 0;
        if (c.Goes(now)) went = now;
        if (i % 11 == 0 && !c.drawing()) {
            wanted = wanted || now >= 0.1;
            const bool going = wanted && c.seen() == was;   // what's seen isn't where it's wanted
            c.Next(c.seen());
            if (going) c.Next(c.other());
            for (int f = 0; f < 2; ++f)
                for (int g = 0; g < 2; ++g) {
                    const int b = c.face(f).drawing;
                    if (b >= 0 && (b == c.face(g).shown || b == c.face(g).before || (f != g && b == c.face(g).drawing))) apart = false;
                    if (b >= changeover::kBuffers) apart = false;
                }
        }
        fresh = fresh && c.face(c.seen()).shown >= 0 && now - seenAt < 0.016;
    }
    check("the other face takes over once SteamVR has surely taken it", took > 0.1 + changeover::kTaken && took < 0.18 && c.seen() != was);
    check("...and the first goes a frame later", both && went >= took + changeover::kBoth && went < took + changeover::kBoth + 0.002);
    check("what's seen is drawn afresh all along", fresh);
    check("no picture is drawn where one is shown", apart);
    check("and it's over", !c.changing());

    c.Next(c.seen()), c.Next(c.other()), c.Up(c.seen(), 1), c.Up(c.other(), 1);
    check("on its way again", c.changing());
    c.Hidden();
    check("hidden on the way, it's called off", !c.changing() && !c.TakesOver(2) && !c.Goes(2));
    // The new picture finished first. The old overlay is still drawing for the
    // same pose when the timer expires. Don't cancel it or reuse its buffers.
    c.Next(c.seen()), c.Up(c.seen(), 3);
    c.Next(c.other()), c.Up(c.other(), 3);
    const int pending = c.Next(c.seen());
    check("the timer waits for both pictures", !c.TakesOver(3.05) && c.face(c.seen()).drawing == pending);
    const int previous = c.face(c.seen()).shown;
    c.Up(c.seen(), 3.06);
    check("the outgoing overlay keeps both buffers through the overlap",
          c.TakesOver(3.06) && c.face(c.other()).has(previous) && c.face(c.other()).has(pending));
    check("the next draw leaves both alone", !c.face(c.other()).has(c.Next(c.seen())));
    c.Hidden();
    check("exclusive VR discards both pending draws", !c.drawing() && !c.changing() && c.Reserve(false,4));
    changeover::Changeover trial;
    trial.Reserve(false, 0);
    trial.Up(0, 0);
    for (int i = 1; i <= 12; ++i) {
        check("reserve both before drawing", trial.Reserve(true, i));
        const int aborted = trial.face(trial.other()).drawing;
        check("don't reserve a live slot twice", trial.Next(trial.other()) < 0);
        trial.Up(trial.seen(), i);
        const int front = trial.face(trial.seen()).shown;
        trial.AbortSpare(i);
        check("retain accepted front and cancel takeover", !trial.TakesOver(i + .02) && trial.face(trial.seen()).shown == front);
        check("delay retries", !trial.Reserve(true, i + .03) && !trial.drawing());
        check("front can refresh without the rejected slot", trial.Reserve(false, i + .03) && trial.face(trial.seen()).drawing != aborted);
        trial.Up(trial.seen(), i + .03);
    }
    std::printf("%s\n", failed ? "FAILED" : "all ok");
    return failed ? 1 : 0;
}
