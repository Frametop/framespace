// When framespace begins its pictures (runtime/pace.h): each up in time for the refresh it's drawn for,
// one a refresh, whatever the display's clock does beside ours. No GPU, OpenVR or headset.
#include "../pace.h"

#include <cstdio>

static int failed = 0;
static void check(const char *what, bool ok) {
    failed += !ok;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
}

struct Ran {
    int pictures = 0, off = 0, twice = 0, ticks = 0;
    double most = 0;   // the longest from a picture to its photons
};

// Ten seconds of a display at HZ, pictures up TAKES s after they're begun, ticks JITTER s late at most.
static Ran run(double hz, double takes, double jitter, int each, bool known = true) {
    constexpr double kPhotons = 0.0134, kTick = 0.0055;
    pace::Pace p;
    Ran r;
    const double period = 1 / hz, phase = 0.0031;
    double t = 0, upAt = -1, began = 0;
    long shown = -1;
    for (unsigned n = 0; t < 10; ++n) {
        ++r.ticks;
        if (upAt >= 0 && t >= upAt) p.Up(upAt - began), upAt = -1;
        const double at = t + phase;
        const long count = long(at / period);
        p.Now(t, {at - count * period, hz, kPhotons}, uint64_t(count), known);
        if (upAt < 0 && p.Due(t, each)) {
            const double photons = p.Photons(t);
            p.Began(t), began = t, upAt = t + takes;
            // the first refresh whose picture is taken after it's up
            const long seen = long(std::ceil((at + takes + handtiming::kComposeS) / period - 1e-9));
            if (t > 1) {   // (having learnt how long they take)
                ++r.pictures, r.twice += seen == shown;
                r.off += std::fabs(photons - (double(seen) * period - at + kPhotons)) > 0.002;
                r.most = std::max(r.most, photons);
            }
            shown = seen;
        }
        t += p.Sleep(t, kTick) + jitter * ((n * 7919) % 100) / 100;
    }
    return r;
}

int main() {
    pace::Pace urgent;
    urgent.Now(1, {0,90,.0134}, 90, false);
    urgent.Began(1);
    check("borrow one refresh for uncovered gaze", !urgent.Due(1.012,2) && urgent.Priority(1.012,2.5,true)
          && !urgent.Priority(1.012,2.5,false) && !urgent.Priority(1.012,4,true));
    urgent.Prioritized(1.012);
    check("bound extra frames", !urgent.Priority(1.025,2.5,true) && urgent.Priority(1.1,2.5,true));
    pace::Pace feedback, reference;
    for (auto *p : {&feedback,&reference}) {
        p->Now(1,{.007,90,.0134},90,true);
        p->Began(1);
        p->Up(.004,false,17);
    }
    feedback.Behind(0,1.008);
    feedback.Behind(16,1.008);
    check("missing or superseded observations preserve pacing", feedback.Sleep(1,.011)==reference.Sleep(1,.011));
    feedback.Behind(17,1.008);
    feedback.Behind(17,1.009);
    check("one gentle advance for an on-time picture without changing prediction",
          feedback.advances()==1 && std::abs(reference.Sleep(1,.011)-feedback.Sleep(1,.011)-.0002)<1e-8 &&
          feedback.Photons(1)==reference.Photons(1) && feedback.Deadline(1)==reference.Deadline(1));
    feedback.Up(.004,true,18);
    feedback.Behind(18,1.02);
    feedback.Up(.004,false,19);
    feedback.Behind(19,1.1);
    check("local misses and stale feedback cannot add lead", feedback.advances()==1);
    pace::Pace stressed, normal;
    for (auto *p : {&stressed,&normal}) p->Now(1, {0,90,.0134}, 90, true);
    for (int i = 0; i < 20; ++i) {
        stressed.Up(.004,true);
        normal.Up(.004);
    }
    check("under pressure, start while a normal draw would still wait", stressed.Due(1,1) && !normal.Due(1,1));
    // Sample the wait while both draws are still ahead. Once a picture
    // is due, Sleep targets the following refresh.
    for (auto *p : {&stressed,&normal}) p->Now(1, {.007,90,.0134}, 90, true);
    const double delta = normal.Sleep(1,.011) - stressed.Sleep(1,.011);
    check("a burst buys bounded extra lead with the same prediction",
          delta > .001 && delta <= .001501 && stressed.Photons(1) == normal.Photons(1)
          && stressed.Deadline(1) == normal.Deadline(1));
    for (int i = 0; i < 65; ++i) stressed.Up(.004);
    check("normal lead returns after timely frames", std::abs(normal.Sleep(1,.011) - stressed.Sleep(1,.011)) < 1e-8);
    for (const double hz : {72.0, 90.0, 120.0}) {
        const Ran r = run(hz, 0.004, 0.0006, 1);
        std::printf("      %g Hz: %d pictures, %d off, %d for one refresh, %.1f ms ahead at most, %d ticks\n", hz, r.pictures, r.off, r.twice, 1000 * r.most, r.ticks);
        check("a picture for every refresh", std::fabs(r.pictures - 9 * hz) < 3 && r.twice == 0);
        check("...each seen at the one it was drawn for", r.off == 0);
        check("...begun no sooner than it needs to be", r.most < 0.0134 + 0.004 + 0.003 + 0.0055);
        check("...without spinning", r.ticks < 10 * hz * 4);
    }
    const Ran slow = run(90, 0.007, 0.0006, 2);
    check("one for every other refresh, when asked", std::fabs(slow.pictures - 9 * 45) < 3 && slow.off == 0);
    const Ran slower = run(90, 0.014, 0.0006, 1);
    check("pictures slower than the display still come", slower.pictures > 9 * 40);
    const Ran blind = run(90, 0.004, 0.0006, 1, false);
    check("a display that says nothing still gets pictures", blind.pictures > 9 * 45 && blind.pictures <= 9 * 100);
    std::printf(failed ? "%d FAILED\n" : "all ok\n", failed);
    return failed ? 1 : 0;
}
