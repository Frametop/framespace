// Known source textures only. Read the raw stereo result before SteamVR, never a user's app.
#include "bench.h"
#include "rendertarget.h"
#include "../lib/draw/canvas.h"

#include <cmath>
#include <cstdio>

namespace bench {
using rendertarget::Gl;
using rendertarget::Target;
namespace {

// A row of lowercase e's and an adjacent row of black/white bars. Exactly
// five strokes tall, with blank space on both sides. Coordinates in ems.
bool Ink(double u, double v, double bar) {
    if (v >= 2) return int(u / bar) % 2 == 0;
    if (v < .5 || v >= 1.5) return false;
    const int y = int((v - .5) * 5);
    const double x = std::fmod(u, 1.2);
    return x < .2 || (x < 1 && (y == 0 || y == 2 || y == 4 || (y == 1 && x >= .8)));
}

world::TextureData Pattern(int ink, double bar) {
    world::TextureData t;
    t.width = ink * 30, t.height = ink * 3;
    for (int y = 0; y < t.height; ++y)
        for (int x = 0; x < t.width; ++x) {
            int white = 0;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    white += !Ink((x + (i + .5)/4) / ink, (y + (j + .5)/4) / ink, bar);
            const auto c = uint8_t(std::round(255. * white / 16));
            t.rgba.insert(t.rgba.end(), {c, c, c, 255});
        }
    return t;
}

// Compare against area-integrated ink at the exact phase of each picture.
// Residual changes across phases expose shimmer even when the mean is sharp.
struct Score {
    double dark = 0, light = 0, reference = 0, change = 0;
    int blacks = 0, whites = 0, count = 0;
    std::vector<double> previous;
    void Read(const std::vector<uint8_t> &pixels, int eye, int width, double em, double phase, double bar) {
        const double left = width/2 - 15*em + phase, top = width/4 - 1.5*em;
        size_t k = 0;
        for (int y = 0; y < width/2; ++y) for (int x = 0; x < width; ++x) {
            if (x < width/2 - 14*em || x > width/2 + 14*em || y < top || y + 1 > top + 3*em) continue;
            const double sample = pixels[4 * (y * width * 2 + eye * width + x)] / 255.;
            int white = 0;
            for (int i = 0; i < 8; ++i)
                for (int j = 0; j < 8; ++j)
                    white += !Ink((x + (i+.5)/8 - left)/em, (y + (j+.5)/8 - top)/em, bar);
            const double error = sample - white / 64.;
            reference += error*error;
            if (k < previous.size()) {
                const double delta = error - previous[k];
                change += delta*delta;
                previous[k] = error;
            } else previous.push_back(error);
            ++count, ++k;
            if (y < top + 2*em) continue;
            if (white <= 8) dark += sample, ++blacks;
            if (white >= 56) light += sample, ++whites;
        }
    }
};

bool Cards(const Gl &gl, meshgpu::Renderer &renderer, int ink, double height, float bias, int width) {
    const int high = width / 2;
    Target target;
    if (!target.Make(gl, 2 * width, high, 2)) return false;
    const auto head = sheetplan::HeadAt({0,0,0}, {0,0,-1});
    sheetplan::Plan plane;
    plane.centre = {0,0,-1}, plane.out = {0,0,1}, plane.up = {0,1,0}, plane.right = {1,0,0};
    plane.width = 320./393, plane.height = plane.width/2;
    meshgpu::Eye eyes[2];
    if (!backend::Through(head, plane, {width, high}, eyes)) return false;
    const double bar = 1.5/height;   // one cycle per three baseline pixels
    world::MeshData mesh;
    mesh.pos = {0,0,0, 30,0,0, 30,-3,0, 0,-3,0};
    mesh.uv = {0,0, 1,0, 1,1, 0,1};
    mesh.nrm = {0,0,1, 0,0,1, 0,0,1, 0,0,1};
    mesh.idx = {0,1,2,0,2,3};
    world::Draw d{};
    d.mesh = renderer.Mesh(mesh);
    d.parts = {{0,6,0}};
    d.hi[0] = 30, d.lo[1] = -3;
    world::Material mat;
    mat.m.flags = FT_MAT_UNLIT | FT_MAT_DOUBLE_SIDED | FT_MAT_TEXT;
    for (auto &v : mat.m.base) v = 1;
    mat.base = renderer.Texture(Pattern(ink, bar));
    if (!mat.base || !d.mesh) return false;
    d.mats = {mat};
    const double scale = height/393;
    Score scores[2];
    float light[3];
    backend::Light(light);
    std::vector<uint8_t> pixels(8*width*high);
    for (int step = 0; step < 8; ++step) {
        const double phase = step/8.;
        d.world = math34::YawAt(0, scale, -15 * scale + phase * plane.width/width, 1.5*scale, -1);
        renderer.Draw({d}, eyes, 2, light);
        glReadPixels(0, 0, 2*width, high, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        for (int e : {0,1}) {
            const auto &m = eyes[e].clip.m;
            const double em = std::abs(m[5] * scale / (m[15] - m[11])) * high/2;
            scores[e].Read(pixels, e, width, em, phase, bar);
        }
    }
    renderer.FreeMesh(d.mesh);
    renderer.FreeTexture(mat.base);
    for (int e : {0,1}) {
        const Score &s = scores[e];
        if (!s.whites || !s.blacks || !s.count) return false;
        const double l = s.light/s.whites, b = s.dark/s.blacks;
        if (!(l > b)) return false;
        std::printf("chart: eye %d ink %d projected %.3f bias %.3f modulation %.4f rms %.4f shimmer %.4f\n",
                    e, ink, height * width/320, bias, (l-b)/(l+b),
                    std::sqrt(s.reference/s.count), std::sqrt(s.change*8/(s.count*7)));
    }
    return glGetError() == GL_NO_ERROR;
}

// The edge follows y = 28 + 0.31*x in a 128-square viewport.
// Score alpha coverage, independent of the texture and its filtering.
bool Silhouette(const Gl &gl, meshgpu::Renderer &renderer, int samples) {
    Target target;
    if (!target.Make(gl, 128, 128, samples)) return false;
    GLint actual = 0;
    glGetIntegerv(GL_SAMPLES, &actual);
    if (actual != samples) return false;
    world::MeshData mesh;
    mesh.pos = {0,0,0, 128,0,0, 128,67.68f,0, 0,28,0};
    mesh.nrm.resize(12);
    mesh.uv.resize(8);
    mesh.idx = {0,1,2,0,2,3};
    world::Draw d{};
    d.mesh = renderer.Mesh(mesh);
    if (!d.mesh) return false;
    d.parts = {{0,6,0}};
    d.hi[0] = 128, d.hi[1] = 68;
    d.mats.resize(1);
    d.mats[0].m.flags = FT_MAT_UNLIT | FT_MAT_DOUBLE_SIDED;
    for (float &v : d.mats[0].m.base) v = 1;
    meshgpu::Eye eye{};
    eye.w = eye.h = 128;
    eye.clip.m[0] = eye.clip.m[5] = 1.f/64;
    eye.clip.m[12] = eye.clip.m[13] = -1;
    float light[3];
    backend::Light(light);
    double error = 0;
    int count = 0;
    std::vector<uint8_t> px(128*128*4);
    for (int phase = 0; phase < 8; ++phase) {
        d.world.m[7] = phase/8.f;
        renderer.Draw({d}, &eye, 1, light);
        glReadPixels(0, 0, 128, 128, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        for (int x = 1; x < 127; ++x) {
            const double line = 28 + phase/8. + .31 * x;
            for (int y = int(line); y <= int(line)+1; ++y) {
                double coverage = 0;
                for (int k = 0; k < 64; ++k)
                    coverage += std::clamp(line + .31*(k+.5)/64 - y, 0., 1.)/64;
                const double diff = coverage - px[(y * 128 + x)*4 + 3]/255.;
                error += diff*diff;
                ++count;
            }
        }
    }
    renderer.FreeMesh(d.mesh);
    std::printf("edge: %d samples coverage rms %.4f\n", actual, std::sqrt(error/count));
    return glGetError() == GL_NO_ERROR && error/count < .1;
}

}  // namespace

int Chart() {
    canvas::Canvas canvas;
    if (!canvas.Open(64, 64)) return 1;
    const Gl gl;
    gputime::Timer timer;
    const bool timing = timer.Open();
    std::printf("chart: 64-bit timing %s\n", timing ? "yes" : "no");
    bool ok = gl.all();
    for (float bias : {0.f, -.125f, -.25f, -.375f, -.5f}) {
        meshgpu::Renderer renderer;
        ok = ok && renderer.Init("chart", bias);
        for (int width : {320, 400}) for (int ink : {14, 20})
            ok = ok && Cards(gl, renderer, ink, ink == 14 ? 8.1 : 5.7, bias, width);
        // Dicer's median lowercase height on the longer walk, and the same
        // geometry under the higher cap.
        for (int width : {320, 400}) ok = ok && Cards(gl, renderer, 20, 4., bias, width);
        if (ok && !bias) {
            std::printf("chart: NPOT mips %s, anisotropy %.1fx\n", renderer.anyMips() ? "yes" : "no", renderer.anisotropy());
            ok = FocusChart(renderer) && Silhouette(gl, renderer, 2);
            GLint maxSamples = 0;
            glGetIntegerv(GL_MAX_SAMPLES_EXT, &maxSamples);
            if (maxSamples >= 4) ok = ok && Silhouette(gl, renderer, 4);
            else std::printf("edge: 4 samples unavailable\n");
        }
        renderer.Done();
    }
    canvas.Close();
    if (!ok) std::fprintf(stderr, "space: chart unavailable or unreadable\n");
    return ok ? 0 : 1;
}
}  // namespace bench
