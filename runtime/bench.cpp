// The picture's benchmark (bench.h).
#include "bench.h"
#include "rendertarget.h"
#include "standing.h"
#include "insetpass.h"
#include "foveation_pass.h"
#include "textcrop.h"

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

#ifdef FRAMESPACE_VRS_LAB
#include "vrs/lab.h"
#endif

namespace bench {
using rendertarget::Gl;
using rendertarget::Target;

namespace {

using backend::kSamples;
constexpr double kWarm = 1.0;      // seconds drawn first, for the GPU to come up to speed

using Clock = std::chrono::steady_clock;
double Since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

double Median(std::vector<double> v) {
    std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end());
    return v[v.size() / 2];
}

}  // namespace

bool Run(const meshgpu::Renderer &renderer, const backend::Head &view, const std::vector<world::Draw> &draws, quality::Request request, int pictures, bool motion) {
    const Gl gl;
    gputime::Timer timer;
    if (!gl.all() || !timer.Open()) return std::fprintf(stderr, "space: the GPU can't be timed\n"), false;
    const int side = request.cap(true);
    auto head = view;
    head.sharp = 1203;  // fixed reference, measured on Frame
    standing::Standing standing(request.mode != quality::Mode::Baseline);
    if (!standing.Stand(head, draws, side, 0)) return std::fprintf(stderr, "space: nothing to time\n"), false;
    const auto p = standing.plan();
    const auto px = standing.px();
    meshgpu::Eye eyes[2];
    backend::Through(head, p, px, eyes);
    float light[3];
    backend::Light(light);
    Target target;
    if (!target.Make(gl, 2 * side, side, kSamples)) return std::fprintf(stderr, "space: the GPU won't draw its buffers %dx\n", kSamples), false;

    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    std::printf("bench: quality %s cap %d fit %d, samples %d, %.3f x %.3f m, %.1f px/tan\n",
                Name(request.mode), side, standing.arm(), samples, p.width, p.height, px.w * p.away / p.width);
    if (samples != kSamples) return std::fprintf(stderr, "space: unexpected sample count\n"), false;
    const bool split = request.mode == quality::Mode::Focus && side > 2048;
    focus::Pass pass;
    Target output;
    if (split && (!pass.Make() || !output.Make(gl, 2*side, side, 1)))
        return std::fprintf(stderr, "space: focus targets unavailable\n"), false;
    const bool window = request.mode == quality::Mode::InsetHead;
    inset::Pass fine;
    sheetplan::Plan insetPlan;
    if (window && (!fine.Make() || !output.Make(gl,2*inset::width,inset::height,1)))
        return std::fprintf(stderr,"space: inset targets unavailable\n"), false;
    const auto need = standing::Needed(p, head, draws);
    const auto look = sheetplan::Look(head);
    std::printf("bench: visible %.3f x %.3f m, eyes %.3f/%.3f m from plane\n", need.rect.x1 - need.rect.x0,
                need.rect.y1 - need.rect.y0, (look.eye[0]-p.centre).dot(p.out), (look.eye[1]-p.centre).dot(p.out));
    int labels = 0;
    for (const auto &draw : draws)
        for (const auto &mat : draw.mats)
            if (mat.m.flags & FT_MAT_TEXT) ++labels;
    std::printf("bench: %d text materials, mip bias %.3f\n", labels, request.textBias());
    if (split && std::max(px.w,px.h) > quality::kDirectSide) {
        const auto point = focus::Target(head,draws);
        const focus::Crop tiles[] = {focus::Project(eyes[0].clip,px.w,px.h,point),focus::Project(eyes[1].clip,px.w,px.h,point)};
        const auto label = focus::TextRegion(draws,eyes[0].clip,eyes[1].clip,px.w,px.h,tiles);
        if (label.any()) for (int e : {0,1}) {
            const auto &c = label.eye[e];
            int tris = 0;
            for (const auto &it : drawlist::For(draws,focus::Remap(eyes[e].clip,px.w,px.h,c),eyes[e].at)) {
                tris += it.draw->parts[it.part].count / 3;
                if (it.draw->mats[it.part].m.flags & FT_MAT_TEXT)
                    std::printf("bench: eye %d native text for app %llu\n",e,(unsigned long long)it.draw->app);
            }
            std::printf("bench: %dx%d extra text area, %d triangles\n",c.w,c.h,tris);
        }
    }
    sheetplan::Plan previous;
    sheetplan::Pixels oldPx;
    int overlap = 0, pairs = 0;
    unsigned detail = 0, baseOnly = 0, textPairs = 0;
    auto draw = [&](const meshgpu::Eye *views, const focus::Centres *point) {
        if (split && std::max(views[0].w, views[0].h) > quality::kDirectSide)
            return pass.Draw(output.fbo, renderer, draws, views, light, point);
        glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
        renderer.Draw(draws, views, 2, light);
        static const GLenum depth = GL_DEPTH_ATTACHMENT;
        gl.glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &depth);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return true;
    };
    std::vector<double> gpu, cpu, density;
#ifdef FRAMESPACE_VRS_LAB
    vrs::ClearTrial clears;
#endif
    const auto start = Clock::now();
    while (int(gpu.size()) < pictures) {
        const double elapsed = Since(start);
        if (elapsed > kWarm + 5 + pictures * .25)
            return std::fprintf(stderr, "space: no reliable benchmark timing\n"), false;
        const auto t = Clock::now();
        meshgpu::Eye old[2];
        bool pair = false;
        if (motion && elapsed >= kWarm) {
            const double seconds = gpu.size() / 90., yaw = .6 * std::sin(seconds * 1.4);
            // Lean toward the table and back, then hold the usual distance through recovery.
            const double lean = seconds < 4 ? .25 * std::pow(std::sin(seconds * M_PI / 4), 2) : 0;
            head = sheetplan::HeadAt(look.between + avatar::Vec{.16 * std::sin(seconds), .03 * std::cos(1.3 * seconds), -lean},
                                     {-std::sin(yaw), 0, -std::cos(yaw)});
            head.sharp = 1203;
            if (!overlap) {
                previous = standing.plan(), oldPx = standing.px();
                const int before = standing.times();
                if (!standing.Stand(head, draws, side, seconds)) return std::fprintf(stderr, "space: replay left the scene\n"), false;
                if (before != standing.times()) overlap = 4;  // kTaken at 90 Hz
            }
            if (!backend::Through(head, standing.plan(), standing.px(), eyes)) return false;
            pair = overlap && backend::Through(head, previous, oldPx, old);
        }
        const auto before = pass.pairs, reduced = pass.baseOnly, textBefore = pass.textPairs;
#ifdef FRAMESPACE_VRS_LAB
        vrs::fullClear = clears.Full(gpu.size());
#endif
        timer.Begin({gpu.size(), request.mode, pair});
        const focus::Centres point = split ? focus::Target(head, draws) : avatar::Vec{};
        if (!draw(eyes, &point) || (pair && !draw(old, &point))) {
            timer.End();
            return std::fprintf(stderr, "space: stereo draw failed\n"), false;
        }
        if (window && !pair) {
            insetPlan = inset::Choose(head,standing.plan(),standing.px().w,inset::Forward(),insetPlan);
            if (insetPlan.any) {
                meshgpu::Eye high[2];
                if (!backend::Through(head,insetPlan,{inset::width,inset::height},high) ||
                    !fine.Draw(output.fbo,renderer,draws,high,light,{head,insetPlan,inset::Forward()})) return timer.End(), false;
            }
        }
        timer.End();
        const double ms = Since(t) * 1e3;
        glFinish();
        timer.Read([&](quality::Picture sample, double result) {
            if (elapsed < kWarm) return;
            if (overlap) --overlap;
            pairs += sample.overlap;
            detail += pass.pairs - before;
            if (window && !pair && insetPlan.any) ++detail;
            baseOnly += pass.baseOnly - reduced;
            textPairs += pass.textPairs - textBefore;
            const auto &plane = standing.plan();
            density.push_back(standing.px().w * (sheetplan::Look(head).between - plane.centre).dot(plane.out) / plane.width);
#ifdef FRAMESPACE_VRS_LAB
            clears.Record(sample.id,result);
#endif
            gpu.push_back(result), cpu.push_back(ms);
        });
    }
    if (window) std::printf("bench: inset %u stereo pairs, %dx MSAA\n",detail,fine.samples);
    if (split) std::printf("bench: focus %u stereo pairs, %u base only (measured faces)\n", detail, baseOnly);
    if (split) std::printf("bench: %u extra stereo text crops\n",textPairs);
    if (motion) std::printf("bench: motion, %d refits, %d overlap pictures, %d recoveries, median %.1f px/tan\n",
                            standing.times()-1, pairs, standing.recoveries(), Median(density));
    std::sort(gpu.begin(), gpu.end());
    auto pct = [&](size_t percent) { return gpu[(gpu.size() * percent - 1) / 100]; };
    std::printf("bench: %zu valid, GPU p50/95/99 %.3f/%.3f/%.3f ms\n", gpu.size(), pct(50), pct(95), pct(99));
    size_t parts = 0, triangles = 0;
    for (const world::Draw &d : draws)
        for (const ft_part &part : d.parts) ++parts, triangles += part.count / 3;
    std::printf("bench: %dx%d an eye, %zu things in %zu parts, %zu triangles: GPU %.2f ms a picture (best %.2f), CPU %.2f ms\n", px.w, px.h, draws.size(), parts,
                triangles, Median(gpu), *std::min_element(gpu.begin(), gpu.end()), Median(cpu));
#ifdef FRAMESPACE_VRS_LAB
    clears.Report();
    if (!motion && split) return vrs::Run(draws,eyes);
#endif
    return true;
}

}  // namespace bench
