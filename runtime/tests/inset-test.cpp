#include "../gaze.h"
#include "../quality.h"
#include "../standing.h"
#include "../../lib/draw/mirror.h"
#include <cassert>

using avatar::Vec;

static gaze::Pair Fixation(const sheetplan::Head &h, Vec target) {
    sheetplan::Look v(h);
    gaze::Pair rays;
    for (int i : {0,1}) {
        auto ray = (target-v.eye[i]).unit();
        rays.dir[i] = {ray.dot(v.right),ray.dot(v.up),-ray.dot(v.ahead)};
    }
    return rays;
}

static Vec Pixel(const sheetplan::Plan &p, Vec eye, Vec target) {
    viewmath::Mat4 clip;
    assert(mirror::Window({p.centre,p.right,p.up,p.out,p.width,p.height},eye,.03,60,clip));
    auto row = [&](int i) {
        auto m = clip.m+i;
        return target.x*m[0]+target.y*m[4]+target.z*m[8]+m[12];
    };
    return p.centre+p.right*(p.width*.5*row(0)/row(3))-p.up*(p.height*.5*row(1)/row(3));
}

int main() {
    auto h = sheetplan::HeadAt({0,1.6,0},{0,0,-1});
    h.sharp = 1203;
    sheetplan::Plan base{{0,1.6,-1.5},{1,0,0},{0,1,0},{0,0,1},6.9,5,1.5,true};
    auto old = inset::Choose(h,base,2048,inset::Forward(),{});
    assert(old.any && old.width < base.width/3);
    assert(std::abs(inset::Density(h,old,inset::Forward())-1203) < .01);
    for (Vec target : {Vec{.05,1.47,-.36},Vec{-.31,1.48,-.85},Vec{.03,.16,-1.78}}) {
        const auto rays = Fixation(h,target);
        auto p = inset::Choose(h,base,2048,rays,old);
        assert(p.any && inset::Covers(h,p,rays,7));
        assert(inset::Density(h,p,rays) >= 900);
        const inset::Mask mask(h,p,rays);
        int i = 0;
        for (auto eye : sheetplan::Look(h).eye) {
            // The center of the shader mask must project onto this
            // specific object in both eyes, including below the viewer.
            const auto screen = Pixel(p,eye,target)-p.centre;
            const double x = mask.eye[i]+mask.eye[i+2]*mask.direction[i]/mask.direction[i+2];
            const double y = mask.eye[i+1]+mask.eye[i+2]*mask.direction[i+1]/mask.direction[i+2];
            assert(std::abs(x-inset::width*(.5+screen.dot(p.right)/p.width)) < .01);
            assert(std::abs(y-inset::height*(.5-screen.dot(p.up)/p.height)) < .01);
            i += 3;
            // Near and far geometry stays on exactly the same ray in
            // the two independently sampled windows.
            auto a = (Pixel(base,eye,target)-eye).unit();
            auto b = (Pixel(p,eye,target)-eye).unit();
            assert((a-b).norm()*1203 < .01);
        }
        auto held = inset::Choose(h,base,2048,rays,p);
        assert(held.any && (held.centre-p.centre).norm() == 0);
    }
    assert(!inset::Choose(h,base,2048,{},old).any);
    auto small = base;
    small.width = 2.5;
    inset::Skips skips;
    assert(!inset::Choose(h,small,2048,inset::Forward(),old,&skips).any);
    // Nothing drawn along the gaze and no sheet under it: no window.
    assert(!inset::Choose(h,base,2048,Fixation(h,{0,-2,-1}),old,&skips,{}).any);
    assert(inset::Choose(h,base,2048,inset::Forward(),old,&skips).any);
    assert(skips.compact == 1 && skips.outside == 1 && skips.guard == 0);
    // Something drawn past the sheet's edge still gets a window facing the
    // gaze. Lying flat on the sheet, it had none (an "outside" skip).
    {
        const Vec past{4,1.3,-1.6};
        const auto rays = Fixation(h,past);
        const inset::Depth hit{(past-sheetplan::Look(h).between).norm(),inset::Depth::Box};
        const auto w = inset::Choose(h,base,2048,rays,{},&skips,hit);
        assert(w.any && skips.outside == 1 && inset::Covers(h,w,rays,inset::kCore));
        assert(std::abs(inset::Density(h,w,rays)-1203) < 60);
        assert(w.out.dot((sheetplan::Look(h).between-w.centre).unit()) > .99);
        // It lies past the sheet's plane, so the window stands nearer,
        // wholly in front of the base, where the compositor shows it.
        assert(inset::Ahead(h,base,w) >= 1 && w.away < hit.metres);
    }
    // The far pond: the gaze meets something 5 m off, well behind the base.
    // The window still covers it, in front of the base, at full sampling.
    {
        const Vec pond{.3,1.1,-5};
        const auto rays = Fixation(h,pond);
        const inset::Depth hit{(pond-sheetplan::Look(h).between).norm(),inset::Depth::Box};
        const auto w = inset::Choose(h,base,2048,rays,{},&skips,hit);
        assert(w.any && inset::Ahead(h,base,w) >= 1 && inset::Covers(h,w,rays,inset::kCore));
        assert(std::abs(inset::Density(h,w,rays)-1203) < 60 && skips.behind == 0);
        // A window it would have kept is dropped once it sits behind.
        auto back = w;
        back.centre = back.centre + back.out*-.5;
        const auto again = inset::Choose(h,base,2048,rays,back,&skips,hit);
        assert(again.any && inset::Ahead(h,base,again) >= 1);
    }
    auto turned = base;
    turned.out = {0,0,-1};
    assert(!inset::Choose(h,turned,2048,inset::Forward(),old).any);

    // SteamVR's pair is parallel: aimed at the right depth it becomes each
    // eye's own fixation, on the object in both eyes.
    for (Vec target : {Vec{.05,1.47,-.36},Vec{-.31,1.48,-.85},Vec{.03,.16,-1.78}}) {
        const auto truth = Fixation(h,target);
        const sheetplan::Look look(h);
        const Vec way = (target-look.between).unit();
        const Vec mean{way.dot(look.right),way.dot(look.up),-way.dot(look.ahead)};
        const gaze::Pair parallel{{mean,mean}};
        const double metres = (target-look.between).norm();
        const auto aimed = gaze::Converge(h,parallel,metres);
        // within a hundredth of a degree, where the parallel pair is off by half the convergence
        assert(aimed.Near(truth,.01) && !parallel.Near(truth,.25));
        // A drawn box along the gaze gives that depth; with none, the sheet's.
        world::Draw box;
        for (int i : {0,1,2}) box.lo[i] = -.02f, box.hi[i] = .02f;
        box.world.m[3] = float(target.x), box.world.m[7] = float(target.y), box.world.m[11] = float(target.z);
        const double steepest = std::max({std::abs(mean.x),std::abs(mean.y),std::abs(mean.z)});
        const auto hit = inset::Fixation(h,base,parallel,{box});
        assert(hit.from == inset::Depth::Box && std::abs(hit.metres-(metres-.02/steepest)) < 1e-3);
        const auto sheet = inset::Fixation(h,base,parallel,{});
        assert(sheet.from == inset::Depth::Sheet && std::abs(sheet.metres*-gaze::Rotate(h.pose,mean).z-1.5) < 1e-6);
        inset::Fixations counts;
        counts.Add(hit,parallel,aimed);
        assert(counts.from[inset::Depth::Box] == 1 && counts.most > .25 &&
               counts.Status().find("none/box/sheet 0/1/0") != std::string::npos);
    }
    // Nothing nearer than a quarter metre, and no depth leaves the pair alone.
    assert(gaze::Converge(h,inset::Forward(),sheetplan::kFar).Near(inset::Forward(),1e-6));
    assert(gaze::Converge(h,inset::Forward(),.01).Valid());

    gaze::Control g(true);
    g.Begin();
    g.InsetPlan(h,old,inset::Forward(),sheetplan::kFar);
    g.Presented();
    for (int i=0;i<3;++i) g.Sample(i*.01,{0,0,-1},Fixation(h,{.50+.001*i,1.6,-1}));
    assert(g.tracking() && g.Due() && g.Urgent());
    g.Begin();
    auto moved = inset::Choose(h,base,2048,g.InsetRays(),old);
    assert(moved.any && (moved.centre-old.centre).norm() > .3);
    g.InsetPlan(h,moved,g.InsetRays(),sheetplan::kFar);
    g.Presented(.03);
    assert(!g.Due() && g.stats.guarded == 1);
    g.Sample(.04,{0,0,-1},Fixation(h,{.51,1.6,-1}));
    assert(!g.Due());
    // A glance within the same window must refresh its mask even with
    // the head still and no new frames from the application.
    auto glance = g;
    const auto smallMove = Fixation(h,{.56,1.6,-1});
    assert(inset::Covers(h,moved,smallMove,7));
    glance.Sample(.05,{0,0,-1},smallMove);
    assert(glance.Due() && !glance.Urgent());
    glance.Begin();
    glance.InsetPlan(h,moved,glance.InsetRays(),sheetplan::kFar);
    glance.Presented(.051);
    assert(!glance.Due());
    const auto largerMove = Fixation(h,{.40,1.6,-1});
    assert(inset::Covers(h,moved,largerMove,0));
    glance.Sample(.06,{0,0,-1},largerMove);
    assert(glance.Due() && glance.Urgent());
    // Track a smooth eye-only sweep on a static scene at headset cadence.
    for (int i = 0; i < 18; ++i) {
        const auto rays = Fixation(h,{.4-.016*i,1.6,-1});
        const double now = .07+i/90.;
        if (i) glance.Sample(now,{0,0,-1},rays);
        assert(glance.Due());
        glance.Begin(now);
        moved = inset::Choose(h,base,2048,glance.InsetRays(),moved);
        assert(moved.any && glance.InsetRays().Near(rays,.01));
        glance.InsetPlan(h,moved,glance.InsetRays(),sheetplan::kFar);
        glance.Presented(now+.003);
        assert(!glance.Due());
    }
    auto expired = g;
    expired.Expire(.2);
    assert(expired.Due() && !expired.tracking() && expired.InsetRays().Near(inset::Forward(),.01));
    g.Reset("no consent");
    assert(g.Due() && g.InsetRays().Near(inset::Forward(),.01));

    quality::Request req;
    assert(req.Parse("inset-head") && !quality::Eyes(req.mode));
    assert(req.Parse("inset") && quality::Steer(req.mode) && req.cap()==2048);
    quality::Session session(req,true);
    assert(session.inset() && session.Split(2048));
    for(int i=0;i<16;++i) session.Timed(session.Begin(false),2.2);
    assert(session.cap==2048 && session.inset());
    for(int i=0;i<6;++i) session.Timed(session.Begin(false),5.);
    assert(session.inset() && session.Split(2048));
    session.Lower("inset unavailable");
    assert(!session.inset() && !session.Split(2048));
}
