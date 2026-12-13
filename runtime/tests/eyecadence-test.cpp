#include "../eyepoll.h"
#include <cassert>
using namespace gaze;
using eyeconsent::Grant;

static Pair Input(int change) {
    const double x = .1+.01*std::sin(change*.23);
    return {{Vec{x+.032,.03,-1}.unit(),Vec{x-.032,.03,-1}.unit()}};
}

int main() {
    const Vec head{0,0,-1};
    for (int hz : {72,90,120,144}) for (int gap=2; gap<=6; ++gap) {
        Control c(true);
        c.Refresh(hz);
        int next=0, change=0;
        Pair pair{};
        for (int i=0; i<10*hz; ++i) {
            if (i>=next) {
                pair=Input(++change);
                next=i+(change%2 ? gap : 1);
            }
            c.Sample(double(i)/hz+.0015*std::sin(2.49*i),head,pair);
            if (i>=hz) assert(c.tracking());
        }
        c.Expire(10.091);
        assert(!c.tracking());
    }
    for (auto event : {Stats::Scene, Stats::Ipd, Stats::Universe, Stats::Seated, Stats::Standing, Stats::Dashboard, Stats::Doff}) {
        for (Eligibility gate : {Eligibility{true,true,true}, {false,true,true}, {true,false,true}, {true,true,false}}) {
            Poll p(true);
            Control c(true);
            int reads = 0;
            auto tick = [&](int i) {
                p.Tick(c,true,i,head,Grant::Steam,[]{return Eligibility{true,true,true};},
                       [&]{return Input(++reads);},[&]{return i/90.;});
            };
            for (int i=1;i<150;++i) tick(i);
            assert(c.tracking());
            const int before = reads;
            p.Event(c,event,[&]{return gate;});
            const bool clear = gate.sceneClear && gate.allowed && gate.worn &&
                               event != Stats::Dashboard && event != Stats::Doff;
            tick(149); // A duplicate frame never samples.
            assert(reads == before && c.stats.events[event] == 1);
            assert(c.tracking() == (clear && event == Stats::Scene));
            if (clear && event != Stats::Scene) assert(c.Due());
            for (int i=150;i<=152;++i) tick(i);
            assert(c.tracking() == clear && reads == before + (clear ? 3 : 0));
        }
    }
    for (bool allowed : {true,false}) {
        Poll p(true);
        Control c(true);
        int reads=0;
        auto tick = [&](int i,bool due,bool permission) {
            p.Tick(c,true,i,head,Grant::Steam,[&]{return Eligibility{true,true,permission};},
                   [&]{return Input(++reads);},[&]{return i/90.+(due?.003:0);},"inactive",due);
        };
        for (int i=1;i<=120;++i) tick(i,false,true);
        assert(!reads);
        tick(120,true,allowed);
        tick(120,true,true);
        assert(reads==int(allowed)); // Withdrawing between ticks blocks the deferred read.
    }
    enum Gap { Handoff, Removed, Denied, Blocked, OptOut, Stall, LostPose };
    for (Gap gap : {Handoff,Removed,Denied,Blocked,OptOut,Stall,LostPose}) {
        Control c(true);
        Poll p(true);
        int reads=0;
        auto tick = [&](int i,bool resume) {
            double now=i/90.;
            if (!resume && gap==Stall) return;
            p.Tick(c,resume,i,!resume && gap==LostPose ? Vec{} : head,
                   !resume && gap==OptOut ? Grant::Off : Grant::Steam,
                   [&]{return Eligibility{resume || gap!=Blocked,resume || gap!=Removed,resume || gap!=Denied};},
                   [&]{return Input(++reads);},[&]{return now;});
        };
        for (int i=1;i<150;++i) tick(i,true);
        assert(c.tracking());
        const auto before=reads;
        for (int i=150;i<160;++i) tick(i,false);
        assert(reads==before);
        for (int i=160;i<253;++i) {
            tick(i,true);
            if (gap!=Handoff && i<250) assert(reads==before);
            assert(c.tracking()==(i>=(gap==Handoff ? 162 : 252)));
        }
    }
}
