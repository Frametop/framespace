// GPU regression for the live focus pass. Synthetic pixels only.
#include "bench.h"
#include "foveation_pass.h"

#include <cstdio>

namespace bench {

bool FocusChart(meshgpu::Renderer &renderer) {
    constexpr int w = 2176, h = 800;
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
    rect(-700,-350,2000,700,true);
    for (int x = -40; x < 40; x += 2) rect(x,9,1,40,false);
    meshgpu::Eye eyes[2]{};
    for (int e : {0,1}) {
        eyes[e].x = e*w, eyes[e].w = w, eyes[e].h = h;
        eyes[e].clip.m[12] = (e ? 74.f : -74.f)/w;
    }
    const float light[] = {0,0,1};
    const avatar::Vec centre{};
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
                if (x >= -40 && x < 40 && x%2 == 0) {
                    if (p[0] > 2 || p[1] < 253 || p[3] < 253) return false;
                } else if (std::abs(p[0]-128) > 2 || p[1] > 2 || std::abs(p[3]-128) > 2) return false;
            }
        }
        if (line[4*w-1] < 126 || line[4*w+3] != 0) return false;
        // Move to the clipped edge, then drop one eye. Reuse must clear
        // the old crop and the whole unseen eye, even on a base-only draw.
        const avatar::Vec edge{.96,0,0};
        if (!pass.Draw(out.fbo, renderer, draws, eyes, light, &edge) || pass.pairs != 2) return false;
        read(0);
        if (line[4*w-1] < 126 || line[4*w+3] != 0) return false;
        eyes[1].sees = false;
        if (!pass.Draw(out.fbo, renderer, draws, eyes, light, &centre) || pass.baseOnly != 1) return false;
        read(32);
        return line[4*w-1] >= 126 && std::all_of(line.begin()+4*w, line.end(), [](uint8_t b){ return !b; });
    };
    const bool ok = check() && glGetError() == GL_NO_ERROR;
    renderer.FreeMesh(mesh);
    if (ok) std::puts("focus: stereo bars, alpha, occlusion, seam and reuse passed");
    return ok;
}

}  // namespace bench
