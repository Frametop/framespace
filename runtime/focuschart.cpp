// GPU regression for the live focus pass. Synthetic pixels only.
#include "bench.h"
#include "foveation_pass.h"
#include "gaze.h"
#include "gputime.h"
#include "insetpass.h"

#include <algorithm>
#include <array>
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
    if (w == 2048) {
        // Reuse the quad builder. Here a unit in x or y spans one fine
        // output sample, even when the underlying room sheet is coarse.
        inset::Pass fine;
        rendertarget::Target layer;
        if (!fine.Make() || !layer.Make(gl,2*inset::width,inset::height,1)) return false;
        meshgpu::Eye pair[2]{};
        for (int e : {0,1}) {
            auto &v = pair[e];
            v.x = e*inset::width;
            v.w = inset::width;
            v.h = inset::height;
            v.clip.m[0] = float(w)/v.w;
            v.clip.m[5] = float(w)/v.h;
            v.clip.m[12] = (e ? 32.f : -32.f)/v.w;
        }
        rect(-600,-50,1200,100,true);
        for (int x=-40;x<40;x+=2) rect(x,-10,1,20,false);
        rect(-600,-10,200,20,false);
        rect(400,-10,200,20,false);
        const float sun[] = {0,0,1};
        const auto head = sheetplan::HeadAt({},{0,0,-1},0);
        const sheetplan::Plan window{{0,0,-1},{1,0,0},{0,1,0},{0,0,1},1.536,1.344,1,true};
        auto render = [&](gaze::Pair rays, bool debug = false) {
            return fine.Draw(layer.fbo,renderer,draws,pair,sun,{head,window,rays},debug);
        };
        if (!render(inset::Forward())) return false;
        std::vector<uint8_t> line(8*inset::width);
        glReadPixels(0,inset::height/2,2*inset::width,1,GL_RGBA,GL_UNSIGNED_BYTE,line.data());
        for (int e : {0,1}) {
            auto *p = line.data()+4*e*inset::width;
            if (p[3] || p[4*inset::width-1] || p[4*32+3]) return false;
            for (int x=-40;x<40;++x) {
                auto bar = p+4*(inset::width/2+(e ? 16 : -16)+x);
                if (x%2 ? bar[3] != 0 : bar[0] || bar[2] || bar[1] != 255 || bar[3] != 255) return false;
            }
        }
        draws.clear();
        // Drive the mask across an opaque area without moving the backing
        // texture. Check both axes, independent convergence and clear corners.
        rect(-600,-500,1200,1000,false);
        using Pixel = std::array<uint8_t,4>;
        auto read = [&](int e, int x, int y) {
            Pixel pixel{};
            glReadPixels(e*inset::width+inset::width/2+x,inset::height/2+y,
                         1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel.data());
            return pixel;
        };
        auto alpha = [&](int e, int x, int y) { return int(read(e,x,y)[3]); };
        if (!render(inset::Forward())) return false;
        for (int e : {0,1}) {
            // Flat colour must survive the entire feather at full strength.
            for (int x=-350; x<=350; x+=25) {
                const auto pixel = read(e,x,0);
                if (pixel[0] || pixel[1] != 255 || pixel[2]) return false;
            }
            const int mid = alpha(e,350,0);
            if (mid <= 0 || mid >= 255 || std::abs(mid-alpha(e,0,350)) > 2 ||
                alpha(e,400,400) || alpha(e,0,550) || alpha(e,-550,0)) return false;
        }
        for (int sign : {-1,1}) {
            gaze::Pair rays;
            for (int e : {0,1})
                rays.dir[e] = avatar::Vec{e ? -.12 : .12,sign*.25,-1}.unit();
            if (!render(rays)) return false;
            for (int e : {0,1}) {
                int x = e ? -120 : 120, y = -sign*250;
                if (alpha(e,x,y) != 255 || alpha(e,x,-y) || alpha(e,-x,y) >= 250 ||
                    alpha(e,0,sign*660) || alpha(e,0,-sign*660)) return false;
            }
        }
        draws.clear();
        // The developer marker is a filled hard-edged disc even over the room.
        gaze::Pair aim;
        aim.dir[0] = avatar::Vec{.16,0,-1}.unit();
        aim.dir[1] = avatar::Vec{-.16,0,-1}.unit();
        if (!render(aim,true)) return false;
        for (int e : {0,1}) {
            int x = e ? -160 : 160;
            // The disc is the 14 degree core: about 265 samples here.
            if (read(e,x,0) != Pixel{0,255,255,255} || alpha(e,x,230) != 255 ||
                alpha(e,x,300) || alpha(e,-x,0)) return false;
        }
        if (!render(aim) || alpha(0,160,0) || alpha(1,-160,0)) return false;
        // Consecutive untextured frames must not leave scratch_.colour bound as
        // a sampler in Gallium/Zink and force a renderpass split per draw call.
        gputime::Timer timer;
        if (timer.Open()) {
            auto measure = [&](int count) {
                draws.clear();
                for (int k = 0; k < count; ++k) {
                    rect(-600,-500,1200,1000,false);
                    draws.back().world.m[11] = -.4f - k * .01f;
                }
                std::vector<double> samples;
                for (int f = 0; f < 8; ++f) {
                    timer.Begin();
                    if (!render(inset::Forward())) return -1.;
                    glBindFramebuffer(GL_FRAMEBUFFER,0);
                    timer.End();
                    glFinish();
                    timer.Read([&](quality::Picture, double ms) {
                        if (f >= 2) samples.push_back(ms);
                    });
                }
                if (samples.empty()) return -1.;
                std::sort(samples.begin(),samples.end());
                return samples[samples.size()/2];
            };
            const double one = measure(1), many = measure(32);
            if (!(one > 0 && many > 0) || many > std::max(one * 6., one + 6.)) {
                std::fprintf(stderr,"inset: untextured reuse regression (1 draw %.2f ms, 32 draws %.2f ms)\n",one,many);
                return false;
            }
        }
        draws.clear();
        std::printf("inset: %dx stereo bars, alpha and feather passed\n",fine.samples);
    }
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
