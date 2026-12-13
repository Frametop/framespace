#include "../gaze.h"
#include "../eyepoll.h"
#include "../../lib/draw/mirror.h"
#include <cassert>
#include <limits>

using namespace gaze;

static Pair look(double x, double y = .04) {
    return {{Vec{x+.032,y,-1}.unit(),Vec{x-.032,y,-1}.unit()}};
}

static View fixture() {
    View v{};
    v.head = sheetplan::HeadAt({},{0,0,-1});
    v.w = 2560, v.h = 1792, v.forward = {0,0,-1};
    mirror::Glass g;
    g.centre = {0,0,-1}, g.right = {1,0,0}, g.up = {0,1,0}, g.out = {0,0,1};
    g.width = 4, g.height = 2.8;
    for (int e : {0,1})
        assert(mirror::Window(g,sheetplan::Look(v.head).eye[e],.03,60,v.clip[e]));
    return v;
}

int main() {
    using namespace eyeconsent;
    assert(Allows(Grant::Steam,true) && !Allows(Grant::Steam,false));
    assert(!Allows(Grant::Off,false) && !Allows(Grant::Off,true));
    assert(Allows(Grant::Shadow,false) && !Allows(Grant::Shadow,true));
    assert(Allows(Grant::Steer,false) && Allows(Grant::Steer,true));
    const auto view = fixture();
    const auto right = look(.5,.23);
    for (int e : {0,1}) {
        // Known off-axis rays through two asymmetric projections.
        const float m[4][4] = {{.9f,0,e ? -.18f : .18f,0},{0,1.1f,.09f,0},{0,0,-1,-.1f},{0,0,-1,0}};
        const auto d = right.dir[e];
        auto ray = Unproject(m,-d.x*m[0][0]/d.z-m[0][2],-d.y*m[1][1]/d.z-m[1][2],{});
        assert((ray-d).norm() < 1e-6);
        assert(!Unproject(m,1.1,0,{}).norm());
        assert(!Unproject(m,0,std::numeric_limits<double>::quiet_NaN(),{}).norm());
    }
    assert(right.Valid() && !Pair{}.Valid());
    Pair bad = right;
    bad.dir[0] = look(-.45).dir[0];
    assert(!bad.Valid());
    bad = right, bad.dir[1] = look(.5,-.1).dir[1];
    assert(!bad.Valid());
    world::Draw pane{};
    pane.world = math34::YawAt(0,1,0,0,-1);
    pane.lo[0] = pane.lo[1] = -1, pane.hi[0] = pane.hi[1] = 1;
    const std::vector<world::Draw> scene{pane};
    const auto hit = view.Aim(right,scene).point;
    for (int e : {0,1}) {
        const Vec eye = sheetplan::Look(view.head).eye[e];
        const Vec dir = hit.at[e]-eye;
        const Vec p = eye + dir*(-1/dir.z);
        assert(std::abs(p.x-.5)*640 < .25 && std::abs(p.y-.23)*640 < .25);
    }
    assert(!view.Covers(right,view.forward) && view.Covers(right,hit));
    assert(focus::Project(view.clip[0],view.w,view.h,hit.at[0]).y < view.h/2-focus::kTileHeight/2);
    assert(!view.Aim(right,{}).accepted && !view.Aim(bad,scene).accepted);
    pane.clipHi[0] = .2;
    const auto gap = view.Aim(right,{pane});
    assert(gap.accepted && gap.noHit && view.Covers(right,gap.point));
    pane = scene.front();
    pane.world = math34::YawAt(0,1,0,0,-.15);
    const auto near = view.Aim(right,{pane});
    assert(near.accepted && near.mismatch);
    auto missing = view;
    missing.clip[1].m[8] += 4;
    assert(!missing.Aim(right,scene).accepted);

    const Vec head{0,0,-1};
    auto dense = view;
    dense.w = 9600;
    const auto tight = dense.Aim(right,scene);
    assert(tight.accepted && tight.narrow && !dense.Covers(right,tight.point));
    Control edge(true);
    edge.Choose(dense,scene);
    for (int i=1;i<=3;++i) edge.Sample(i*.01,head,look(.497+i*.001,.23));
    edge.Begin();
    edge.Choose(dense,scene);
    edge.Presented();
    assert(edge.stats.narrow == 1 && edge.stats.onTarget == 1 && !edge.stats.guarded);
    edge.Sample(.04,head,look(.50,.20)); // Over one degree, still inside the smaller guard.
    assert(!edge.Due());
    dense.w = 24000;
    assert(!dense.Aim(right,scene).accepted);
    Control live(true), shadow(false);
    for (auto *c : {&live,&shadow}) {
        assert(c->Choose(view,scene).at[0].x == 0);
        c->Sample(.01,head,look(.498));
        c->Sample(.02,head,look(.499));
        assert(!c->Due());
        c->Sample(.03,head,look(.5));
    }
    assert(!shadow.Due() && shadow.Choose(view,scene).at[0].x == 0);
    assert(shadow.Status().find("head coverage 0/1") != std::string::npos);
    assert(live.Due());
    live.Begin();
    assert(live.Choose(view,scene).at[0].x > .4);
    assert(live.Outgoing(view).at[0].x > .4);
    assert(live.Outgoing(missing).at[0].x == 0);
    assert(live.stats.attempts == 1);
    assert(live.Due());
    live.Presented();
    for (int i = 4; i < 35; ++i) {
        live.Sample(i*.01,head,look(i%2 ? .49 : .51));
        assert(!live.Due());
    }
    live.Sample(.35,head,look(-.5));
    live.Sample(.36,head,look(-.51));
    assert(live.Due() && live.Urgent());
    live.Begin(.3605);
    assert(live.Choose(view,scene).at[0].x < -.4);
    assert(live.GapStart() == .35 && live.stats.readAge[0] == 1);
    live.Reset("revoked");
    live.Presented();
    assert(live.stats.steered == 1 && live.stats.stale == 1);
    assert(live.Due()); // A late fence cannot acknowledge the withdrawal.
    live.Begin();
    assert(live.Choose(view,scene).at[0].x == 0);
    live.Presented();
    assert(!live.Due());

    auto acquire = [&](double start) {
        for (int i = 0; i < 3; ++i) live.Sample(start+i*.011,head,look(.5+i*.001));
        assert(live.Due());
        live.Begin();
        assert(live.Choose(view,scene).at[0].x > .4);
        live.Presented();
    };
    acquire(1);
    live.Sample(1.03,head,{});
    assert(live.Due() && live.Choose(view,scene).at[0].x == 0);
    live.Begin(), live.Presented();
    // SteamVR can supply 15 distinct samples per second on a 90 Hz
    // display. Require three changes, then hold only through a normal gap.
    for (int i = 0; i < 18; ++i) {
        live.Sample(2+i/90.,head,look(.5+(i/6)*.001));
        assert(live.Due() == (i >= 12));
    }
    live.Begin();
    assert(live.Choose(view,scene).at[0].x > .4);
    live.Presented();
    live.Sample(2.2,head,look(.503));
    live.Expire(2.27);
    assert(!live.Due());
    live.Sample(2.28,Vec{.1,0,-1}.unit(),look(.503));
    assert(live.Due() && live.Choose(view,scene).at[0].x == 0);
    live.Begin(), live.Presented();
    for (int i = 0; i < 3; ++i) live.Sample(2.4+i/15.,head,look(.5+i*.001));
    assert(live.Due());
    live.Begin();
    assert(live.Choose(view,scene).at[0].x > .4);
    live.Presented();
    live.Expire(2.63);
    assert(!live.tracking() && !live.Due() && live.Choose(view,scene).at[0].x == 0);
    live.Begin(), live.Presented();
    for (int i = 0; i < 20; ++i) {
        live.Sample(2.7+i*.011,head,look(.49));
        assert(!live.Due());
    }
    acquire(3);
    live.Expire(3.056);
    assert(live.tracking());
    for (int i=4; i<40; ++i) live.Sample(3+i*.011,head,look(.502));
    assert(!live.tracking() && !live.Due());
    live.Reset("revoked");
    assert(live.Due() && live.Choose(view,scene).at[0].x == 0);
    live.Begin(), live.Presented();
    acquire(4);
    for (int i = 3; i <= 14; ++i)
        live.Sample(4+i*.011,Vec{.1,0,-1}.unit(),look(.502+(i%2)*.00001));
    assert(live.Due() && live.Choose(view,scene).at[0].x == 0);

    Poll poll(true);
    Control gated(true);
    gated.Choose(view,scene);
    int reads = 0;
    double now = 0;
    auto tick = [&](int frame, bool enabled, Grant grant, Eligibility gate) {
        now += .011;
        poll.Tick(gated,enabled,frame,head,grant,[&]{ return gate; },
                  [&]{ return look(.5+.001*++reads); },[&]{ return now; });
    };
    const Eligibility ready{true,true,true};
    for (int i = 1; i <= 100; ++i) tick(i,true,Grant::Shadow,ready);
    for (int i = 101; i <= 200; ++i) tick(i,false,Grant::Steer,ready);
    for (int i = 201; i <= 300; ++i) tick(i,true,Grant::Steam,{true,true,false});
    for (int i = 301; i <= 400; ++i) tick(i,true,Grant::Steam,{false,true,true});
    for (int i = 401; i <= 500; ++i) tick(i,true,Grant::Steam,{true,false,true});
    assert(!reads);
    for (int i = 501; i <= 595; ++i) tick(i,true,Grant::Steam,ready);
    assert(reads == 4 && gated.Due());
    tick(595,true,Grant::Steam,ready);
    assert(reads == 4);
    gated.Begin();
    assert(gated.Choose(view,scene).at[0].x > .4);
    gated.Presented();
    tick(596,true,Grant::Steam,{true,true,false});
    assert(gated.Due() && reads == 4 && gated.Choose(view,scene).at[0].x == 0);
    gated.Begin(), gated.Presented();
    for (int i = 597; i <= 691; ++i) tick(i,true,Grant::Steam,ready);
    assert(reads == 8 && gated.Due());
    gated.Begin();
    assert(gated.Choose(view,scene).at[0].x > .4);
    gated.Presented();
    tick(691,true,Grant::Off,ready);
    assert(gated.Due() && reads == 8 && gated.Choose(view,scene).at[0].x == 0);
}
