// The picture's benchmark (bench.h).
#include "bench.h"

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

namespace bench {

namespace {

constexpr int kSamples = 4;        // a pixel, as the live sheet (backend.cpp)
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
    FT_CALL(PFNGLGETQUERYOBJECTUIVEXTPROC, glGetQueryObjectuivEXT);
#undef FT_CALL
    bool all() const {
        return glRenderbufferStorageMultisampleEXT && glFramebufferTexture2DMultisampleEXT && glDiscardFramebufferEXT && glGenQueriesEXT && glBeginQueryEXT &&
               glEndQueryEXT && glGetQueryObjectuivEXT && glDeleteQueriesEXT;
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

bool Run(const meshgpu::Renderer &renderer, const backend::Head &head, const std::vector<world::Draw> &draws, const std::vector<float> &holes, int side,
         int pictures) {
    const Gl gl;
    if (!gl.all()) return std::fprintf(stderr, "space: the GPU can't be timed\n"), false;
    sheetplan::Plan p = sheetplan::Place(head, draws);
    if (!p.any) return std::fprintf(stderr, "space: nothing to time\n"), false;
    const sheetplan::Pixels px = sheetplan::Fit(p, head.sharp, side, {});
    meshgpu::Eye eyes[2];
    backend::Through(head, p, px, eyes);
    float light[3];
    backend::Light(light);
    Target target;
    if (!target.Make(gl, 2 * side, side)) return std::fprintf(stderr, "space: the GPU won't draw its buffers %dx\n", kSamples), false;

    GLuint query = 0;
    gl.glGenQueriesEXT(1, &query);
    std::vector<double> gpu, cpu;
    const auto start = Clock::now();
    while (int(gpu.size()) < pictures) {
        gl.glBeginQueryEXT(GL_TIME_ELAPSED_EXT, query);
        const auto t = Clock::now();
        renderer.Draw(draws, eyes, 2, light, holes);
        const double ms = Since(t) * 1e3;
        static const GLenum depth = GL_DEPTH_ATTACHMENT;
        gl.glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &depth);
        gl.glEndQueryEXT(GL_TIME_ELAPSED_EXT);
        glFinish();
        GLuint ns = 0;
        gl.glGetQueryObjectuivEXT(query, GL_QUERY_RESULT_EXT, &ns);
        if (Since(start) >= kWarm) gpu.push_back(ns / 1e6), cpu.push_back(ms);
    }
    gl.glDeleteQueriesEXT(1, &query);
    size_t parts = 0, triangles = 0;
    for (const world::Draw &d : draws)
        for (const ft_part &part : d.parts) ++parts, triangles += part.count / 3;
    std::printf("bench: %dx%d an eye, %zu things in %zu parts, %zu triangles: GPU %.2f ms a picture (best %.2f), CPU %.2f ms\n", px.w, px.h, draws.size(), parts,
                triangles, Median(gpu), *std::min_element(gpu.begin(), gpu.end()), Median(cpu));
    return true;
}

}  // namespace bench
