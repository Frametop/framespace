// GPU regression for the live focus pass. Synthetic pixels only.
#include "bench.h"
#include "foveation_pass.h"
#include "gaze.h"

#include <cstdio>

namespace bench {

static bool CheckGrid(meshgpu::Renderer &renderer, int w) {
    constexpr int h = 800;
    rendertarget::Gl gl;
    rendertarget::Target out;
    focus::Pass pass;
    if (!pass.Make() || !out.Make(gl, 2*w, h, 1)) return false;
    world::MeshData quad;
    quad.pos = {0,0,0, 1,0,0, 1,1,0, 0,1,0};
    quad.nrm.resize(12);
    quad.uv.resize(8);
    quad.idx = {0,1,2,0,2,3};
    const auto mesh = renderer.Mesh(quad);
    if (!mesh) return false;
    std::vector<world::Draw> draws;
    auto rect = [&](int x, int y, int width, int height, bool glass) {
        world::Draw d{};
        d.mesh = mesh;
        d.parts = {{0,6,0}};
        d.hi[0] = d.hi[1] = 1;
        d.world = {{2.f*width/w,0,0,2.f*x/w, 0,2.f*height/h,0,2.f*y/h, 0,0,1,glass ? .5f : -.5f}};
        d.mats.resize(1);
        auto &m = d.mats[0].m;
        m.flags = FT_MAT_UNLIT | FT_MAT_DOUBLE_SIDED | (glass ? FT_MAT_BLEND : 0);
        m.base[glass ? 0 : 1] = 1;
        m.base[3] = glass ? .5f : 1.f;
        draws.push_back(d);
    };
    // One-pixel bars occlude a translucent red panel. At the far right
    // the panel reaches the stereo seam. Its opposite edge is clear.
    rect(-700,-350,2100,700,true);
    // Both extra strips lie beyond the original 512-pixel core. The
    // complete eye pair must resolve these bars without any base blend.
    for (int start : {-300,-40,280})
        for (int x = start; x < start + (start == -40 ? 80 : 20); x += 2) rect(x,9,1,40,false);
    meshgpu::Eye eyes[2]{};
    for (int e : {0,1}) {
        eyes[e].x = e*w, eyes[e].w = w, eyes[e].h = h;
        eyes[e].clip.m[12] = (e ? 74.f : -74.f)/w;
    }
    const float light[] = {0,0,1};
    const focus::Centres centre{};
    auto check = [&] {
        if (!pass.Draw(out.fbo, renderer, draws, eyes, light, &centre) || pass.pairs != 1) return false;
        std::vector<uint8_t> line(8*w);
        auto read = [&](int y) {
            glBindFramebuffer(GL_FRAMEBUFFER, out.fbo);
            glReadPixels(0, h/2+y, 2*w, 1, GL_RGBA, GL_UNSIGNED_BYTE, line.data());
        };
        read(32);
        for (int e : {0,1}) {
            const int mid = e*w+w/2+(e ? 37 : -37);
            for (int x = -500; x < 500; ++x) {
                const auto *p = &line[4*(mid+x)];
                if (((x >= -40 && x < 40) || (x >= -300 && x < -280) || (x >= 280 && x < 300)) && x%2 == 0) {
                    if (p[0] > 2 || p[1] < 253 || p[3] < 253) return false;
                } else if (std::abs(p[0]-128) > 2 || p[1] > 2 || std::abs(p[3]-128) > 2) return false;
            }
        }
        if (line[4*w-1] < 126 || line[4*w+3] != 0) return false;
        // Move to the clipped edge, then drop one eye. Reuse must clear
        // the old crop and the whole unseen eye, even on a base-only draw.
        const focus::Centres edge(avatar::Vec{.96,0,0});
        if (!pass.Draw(out.fbo, renderer, draws, eyes, light, &edge) || pass.pairs != 2) return false;
        read(0);
        if (line[4*w-1] < 126 || line[4*w+3] != 0) return false;
        eyes[1].sees = false;
        if (!pass.Draw(out.fbo, renderer, draws, eyes, light, &centre) || pass.baseOnly != 1) return false;
        read(32);
        if (line[4*w-1] < 126 || !std::all_of(line.begin()+4*w, line.end(), [](uint8_t b){ return !b; })) return false;

        // A compact text panel beyond head focus. Opaque one-pixel bars
        // cross in front of the translucent layer, with different eye offsets.
        draws.clear();
        eyes[1].sees = true;
        rect(400,9,80,40,true);
        for (int x=400; x<480; x+=2) rect(x,9,1,40,false);
        auto panel = [&](bool tagged) {
            if (tagged) draws.front().mats[0].m.flags |= FT_MAT_TEXT;
            else draws.front().mats[0].m.flags &= ~FT_MAT_TEXT;
            if (!pass.Draw(out.fbo,renderer,draws,eyes,light,&centre)) return -1;
            read(32);
            int sharp = 0;
            for (int e : {0,1}) for (int x=400; x<480; ++x) {
                const auto *p = &line[4*(e*w+w/2+(e ? 37 : -37)+x)];
                sharp += x%2 ? std::abs(p[0]-128)<=2 && p[1]<=2 && std::abs(p[3]-128)<=2
                             : p[0]<=2 && p[1]>=253 && p[3]>=253;
            }
            return sharp;
        };
        const int coarse = panel(false);
        if (coarse < 0 || coarse >= 160 || panel(true) != 160 || pass.textPairs != 1 ||
            panel(false) != coarse || pass.textPairs != 1) return false;
        std::puts("focus: off-axis text, occlusion and removal passed");

        // The head stays still. A simulated eye-only glance should restore
        // one-pixel stripes outside the original tile in both rendered eyes.
        draws.clear();
        for (int x0 : {-480,400}) for (int y : {-180,180})
            for (int x=x0; x<x0+80; x+=2) {
                rect(x,y-20,1,40,false);
                draws.back().world.m[5] = 80.f/w;
                draws.back().world.m[7] = 2.f*(y-20)/w;
            }
        gaze::View view{};
        view.head = sheetplan::HeadAt({0,0,.5},{0,0,-1});
        view.w = w, view.h = h, view.forward = {0,0,-.5};
        mirror::Glass glass;
        glass.centre = view.forward, glass.out = {0,0,1}, glass.up = {0,1,0}, glass.right = {1,0,0};
        glass.width = 2, glass.height = 2.*h/w;
        for (int e : {0,1}) {
            if (!mirror::Window(glass,sheetplan::Look(view.head).eye[e],.03,60,eyes[e].clip)) return false;
            eyes[e].sees = true;
            view.clip[e] = eyes[e].clip;
        }
        gaze::Control tracker(true);
        auto stripes = [&](int x0, int y) {
            tracker.Begin();
            const auto aim = tracker.Choose(view,draws);
            if (!pass.Draw(out.fbo,renderer,draws,eyes,light,&aim)) return -1;
            tracker.Presented();
            read(-y);
            int sharp = 0;
            for (int e : {0,1}) for (int x = x0; x < x0+80; ++x) {
                const int green = line[4*(e*w+w/2+x)+1];
                sharp += x%2 ? green <= 2 : green >= 253;
            }
            return sharp;
        };
        for (int x0 : {-480,400}) for (int y : {-180,180}) {
            const int before = stripes(x0,y);
            for (int i = 0; i < 3; ++i) {
                const double x = (x0+40.5+i*.1)*2/w, up = 2.*y/w;
                tracker.Sample(.01*i,{0,0,-1},{{avatar::Vec{x+.032,up,-1}.unit(),avatar::Vec{x-.032,up,-1}.unit()}});
            }
            if (before < 0 || before >= 160 || !tracker.Due() || stripes(x0,y) != 160) return false;
            tracker.Reset("revoked");
            if (!tracker.Due() || stripes(x0,y) != before) return false;
        }
        std::puts("eyes: synthetic stereo glance and withdrawal passed");
        return true;
    };
    const bool ok = check() && glGetError() == GL_NO_ERROR;
    renderer.FreeMesh(mesh);
    if (ok) std::puts("focus: stereo bars, alpha, occlusion, seam and reuse passed");
    return ok;
}

bool FocusChart(meshgpu::Renderer &renderer) {
    return CheckGrid(renderer,2560) && CheckGrid(renderer,2048);
}

}  // namespace bench
