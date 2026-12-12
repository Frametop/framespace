// The picture's benchmark (bench.h).
#include "bench.h"
#include "standing.h"

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

namespace bench {

namespace {

using backend::kSamples;
constexpr double kWarm = 1.0;      // seconds drawn first, for the GPU to come up to speed

using Clock = std::chrono::steady_clock;
double Since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

// The GPU's extra calls, all there or none.
struct Gl {
#define FT_CALL(type, name) type name = reinterpret_cast<type>(eglGetProcAddress(#name))
    FT_CALL(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC, glRenderbufferStorageMultisampleEXT);
    FT_CALL(PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC, glFramebufferTexture2DMultisampleEXT);
    FT_CALL(PFNGLDISCARDFRAMEBUFFEREXTPROC, glDiscardFramebufferEXT);
    FT_CALL(PFNGLGENQUERIESEXTPROC, glGenQueriesEXT);
    FT_CALL(PFNGLDELETEQUERIESEXTPROC, glDeleteQueriesEXT);
    FT_CALL(PFNGLBEGINQUERYEXTPROC, glBeginQueryEXT);
    FT_CALL(PFNGLENDQUERYEXTPROC, glEndQueryEXT);
    FT_CALL(PFNGLGETQUERYOBJECTUI64VEXTPROC, glGetQueryObjectui64vEXT);
#undef FT_CALL
    bool all() const {
        return glRenderbufferStorageMultisampleEXT && glFramebufferTexture2DMultisampleEXT && glDiscardFramebufferEXT && glGenQueriesEXT && glBeginQueryEXT &&
               glEndQueryEXT && glGetQueryObjectui64vEXT && glDeleteQueriesEXT;
    }
};

// What the live sheet draws into: both eyes' pictures, several samples a pixel.
struct Target {
    GLuint fbo = 0, colour = 0, depth = 0;
    bool Make(const Gl &gl, int w, int h) {
        glGenTextures(1, &colour);
        glBindTexture(GL_TEXTURE_2D, colour);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glGenRenderbuffers(1, &depth);
        glBindRenderbuffer(GL_RENDERBUFFER, depth);
        gl.glRenderbufferStorageMultisampleEXT(GL_RENDERBUFFER, kSamples, GL_DEPTH24_STENCIL8_OES, w, h);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        gl.glFramebufferTexture2DMultisampleEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colour, 0, kSamples);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
        return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    ~Target() { glDeleteFramebuffers(1, &fbo), glDeleteRenderbuffers(1, &depth), glDeleteTextures(1, &colour); }
};

double Median(std::vector<double> v) {
    std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end());
    return v[v.size() / 2];
}

}  // namespace

bool Run(const meshgpu::Renderer &renderer, const backend::Head &view, const std::vector<world::Draw> &draws, quality::Request request, int pictures) {
    const Gl gl;
    if (!gl.all()) return std::fprintf(stderr, "space: the GPU can't be timed\n"), false;
    const int side = request.cap(true);
    auto head = view;
    head.sharp = 1203;  // fixed reference, measured on Frame
    standing::Standing standing(request.mode != quality::Mode::Baseline);
    if (!standing.Stand(head, draws, side, 0)) return std::fprintf(stderr, "space: nothing to time\n"), false;
    const auto &p = standing.plan();
    const auto px = standing.px();
    meshgpu::Eye eyes[2];
    backend::Through(head, p, px, eyes);
    float light[3];
    backend::Light(light);
    Target target;
    if (!target.Make(gl, 2 * side, side)) return std::fprintf(stderr, "space: the GPU won't draw its buffers %dx\n", kSamples), false;

    GLint samples = 0, disjoint = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    glGetIntegerv(GL_GPU_DISJOINT_EXT, &disjoint);
    std::printf("bench: quality %s cap %d fit %d, samples %d, %.3f x %.3f m, %.1f px/tan\n",
                Name(request.mode), side, standing.arm(), samples, p.width, p.height, px.w * p.away / p.width);
    GLuint query = 0;
    gl.glGenQueriesEXT(1, &query);
    std::vector<double> gpu, cpu;
    const auto start = Clock::now();
    while (int(gpu.size()) < pictures) {
        if (Since(start) > kWarm + 5 + pictures * .25) {
            gl.glDeleteQueriesEXT(1, &query);
            return std::fprintf(stderr, "space: no reliable benchmark timing\n"), false;
        }
        gl.glBeginQueryEXT(GL_TIME_ELAPSED_EXT, query);
        const auto t = Clock::now();
        glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
        renderer.Draw(draws, eyes, 2, light);
        const double ms = Since(t) * 1e3;
        static const GLenum depth = GL_DEPTH_ATTACHMENT;
        gl.glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &depth);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        gl.glEndQueryEXT(GL_TIME_ELAPSED_EXT);
        glFinish();
        GLuint64 ns = 0;
        gl.glGetQueryObjectui64vEXT(query, GL_QUERY_RESULT_EXT, &ns);
        glGetIntegerv(GL_GPU_DISJOINT_EXT, &disjoint);
        if (!disjoint && ns && Since(start) >= kWarm) gpu.push_back(ns / 1e6), cpu.push_back(ms);
    }
    gl.glDeleteQueriesEXT(1, &query);
    std::sort(gpu.begin(), gpu.end());
    auto pct = [&](size_t percent) { return gpu[(gpu.size() * percent - 1) / 100]; };
    std::printf("bench: %zu valid, GPU p50/95/99 %.3f/%.3f/%.3f ms\n", gpu.size(), pct(50), pct(95), pct(99));
    size_t parts = 0, triangles = 0;
    for (const world::Draw &d : draws)
        for (const ft_part &part : d.parts) ++parts, triangles += part.count / 3;
    std::printf("bench: %dx%d an eye, %zu things in %zu parts, %zu triangles: GPU %.2f ms a picture (best %.2f), CPU %.2f ms\n", px.w, px.h, draws.size(), parts,
                triangles, Median(gpu), *std::min_element(gpu.begin(), gpu.end()), Median(cpu));
    return true;
}

}  // namespace bench
