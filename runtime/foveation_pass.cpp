#include "foveation_pass.h"
#include "program.h"

namespace focus {
namespace {

const char *vertex = R"(#version 300 es
void main() {
    gl_Position = vec4(gl_VertexID == 1 ? 3. : -1., gl_VertexID == 2 ? 3. : -1., 0., 1.);
}
)";

// Both samples already include all occluders and premultiplied transparency.
// Clamp to each view's texel centres so filtering never reaches another view.
const char *fragment = R"(#version 300 es
precision highp float;
uniform highp sampler2D atlas;
uniform vec4 extent;  // output origin, size
uniform vec4 base;    // atlas origin, size
uniform vec4 tile;    // output origin, size within this eye
uniform vec4 slot;    // detail atlas origin, inverse atlas size
uniform vec4 feather; // where the detail must have no weight
out vec4 colour;
void main() {
    vec2 p = gl_FragCoord.xy - extent.xy;
    vec2 uv = base.xy + clamp(p * base.zw / extent.zw, vec2(.5), base.zw - .5);
    vec2 d = min(p - feather.xy, feather.zw - p);
    float w = smoothstep(0., 64., min(d.x,d.y));
    colour = textureLod(atlas, uv * slot.zw, 0.);
    if (w > 0.) {
        vec2 fine = slot.xy + clamp(p - tile.xy, vec2(.5), tile.zw - .5);
        colour = mix(colour, textureLod(atlas, fine * slot.zw, 0.), w);
    }
}
)";
static_assert(kFeather == 64);

}  // namespace

bool Pass::Make() {
    if (!gl_.all() || !scratch_.Make(gl_, width, height, 2)) return false;
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (samples != 2 || !(program_ = program::Link(vertex, fragment, "space: focus"))) return false;
    glUseProgram(program_);
    glUniform1i(glGetUniformLocation(program_, "atlas"), 0);
    extent_ = glGetUniformLocation(program_, "extent");
    base_ = glGetUniformLocation(program_, "base");
    tile_ = glGetUniformLocation(program_, "tile");
    feather_ = glGetUniformLocation(program_, "feather");
    slot_ = glGetUniformLocation(program_, "slot");
    glUseProgram(0);
    return glGetError() == GL_NO_ERROR;
}

Pass::~Pass() { if (program_) glDeleteProgram(program_); }

bool Pass::Draw(GLuint destination, const meshgpu::Renderer &renderer, const std::vector<world::Draw> &draws,
                const meshgpu::Eye eyes[2], const float light[3], const avatar::Vec *target) {
    const int w = eyes[0].w, h = eyes[0].h;
    if (w <= 0 || h <= 0 || eyes[1].w != w || eyes[1].h != h || !program_ || !destination) return false;
    const double scale = std::min(1., double(kBase) / std::max(w,h));
    const int bw = std::max(1, int(std::round(w*scale))), bh = std::max(1, int(std::round(h*scale)));
    meshgpu::Eye views[4];
    Crop tiles[2]{};
    bool detail = target && eyes[0].sees && eyes[1].sees;
    for (int e : {0,1}) {
        auto &b = views[e];
        b = eyes[e];
        b.x = e*bw, b.y = 0, b.w = bw, b.h = bh;
        if (detail) {
            tiles[e] = Project(b.clip, w, h, *target);
            detail = tiles[e].any();
        }
    }
    if (detail) for (int e : {0,1}) {
        auto &fine = views[2+e];
        const auto &c = tiles[e];
        fine = eyes[e];
        fine.x = e*kTile, fine.y = bh, fine.w = c.w, fine.h = c.h;
        fine.clip = Remap(fine.clip, w, h, c);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, scratch_.fbo);
    renderer.Draw(draws, views, detail ? 4 : 2, light);
    const GLenum depth = GL_DEPTH_ATTACHMENT;
    gl_.glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &depth);
    glBindFramebuffer(GL_FRAMEBUFFER, destination);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 2*w + 2, h + 2);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(program_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scratch_.colour);
    for (int e : {0,1}) {
        if (!eyes[e].sees) continue;
        const auto area = Occupied(eyes[e].clip,w,h,draws);
        if (!area.any()) continue;
        glScissor(e*w+area.x, area.y, area.w, area.h);
        glViewport(e*w, 0, w, h);
        glUniform4f(extent_, e*w, 0, w, h);
        glUniform4f(base_, e*bw, 0, bw, bh);
        glUniform4f(slot_, e*kTile, bh, 1.f/width, 1.f/height);
        if (detail) {
            const auto &c = tiles[e];
            glUniform4f(tile_, c.x, c.y, c.w, c.h);
            glUniform4f(feather_, c.x ? c.x+kGuard : -kFeather, c.y ? c.y+kGuard : -kFeather,
                        c.x+c.w == w ? w+kFeather : c.x+c.w-kGuard, c.y+c.h == h ? h+kFeather : c.y+c.h-kGuard);
        } else glUniform4f(feather_, 0, 0, 0, 0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_SCISSOR_TEST);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (glGetError() != GL_NO_ERROR) return false;
    if (detail) ++pairs; else ++baseOnly;
    return true;
}

}  // namespace focus
