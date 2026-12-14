#include "foveation_pass.h"
#ifdef FRAMESPACE_VRS_LAB
#include "vrs/lab.h"
#endif
#include "program.h"
#include "textcrop.h"

namespace focus {
namespace {

const char *vertex = R"(#version 300 es
uniform vec4 regions[16];
void main() {
    vec4 r = regions[gl_VertexID / 6];
    int i = gl_VertexID % 6;
    gl_Position = vec4(i == 1 || i == 4 || i == 5 ? r.z : r.x,
                       i == 2 || i == 3 || i == 5 ? r.w : r.y, 0., 1.);
}
)";

// Both samples already include all occluders and premultiplied transparency.
// Clamp to each view's texel centres so filtering never reaches another view.
const char *fragment = R"(#version 300 es
precision highp float;
uniform highp sampler2D atlas;
uniform vec4 extent;  // output origin, base scale
uniform vec4 base;    // atlas origin, size
uniform vec4 tile;    // output origin, size within this eye
uniform vec4 slot;    // detail atlas origin, inverse atlas size
uniform vec4 feather; // where the detail must have no weight
uniform vec4 label;     // text crop in this eye, zero when absent
uniform vec2 labelSlot; // text crop origin in the atlas
out vec4 colour;
void main() {
    vec2 p = gl_FragCoord.xy - extent.xy;
    vec2 d = min(p - feather.xy, feather.zw - p);
    float edge = min(d.x,d.y);
    vec2 fine = slot.xy + clamp(p - tile.xy, vec2(.5), tile.zw - .5);
    if (label.z > 0.) {
        vec2 q = p - label.xy;
        vec2 fade = min(q, label.zw - q);
        // Both crops use the same pixel centers and depth. Keep the
        // sharper reconstruction where their feathered edges overlap.
        float weight = 4. * min(fade.x, fade.y);
        if (weight > edge) {
            edge = weight;
            fine = labelSlot + q;
        }
    }
    // Full-resolution pixels coincide exactly. Fetch once in the core,
    // once outside the crop, and only sample both in the feather.
    if (edge < 64.) {
        vec2 uv = base.xy + clamp(p * extent.zw, vec2(.5), base.zw - .5);
        colour = textureLod(atlas, uv * slot.zw, 0.);
        if (edge <= 0.) return;
    }
    vec4 sharp = texelFetch(atlas, ivec2(fine), 0);
    if (edge >= 64.) colour = sharp;
    else colour = mix(colour, sharp, smoothstep(0., 64., edge));
}
)";
static_assert(kFeather == 64 && kColumns == 16 && kTextFade == 16);

}  // namespace

bool Pass::Make() {
    if (!gl_.all() || !scratch_.Make(gl_, width, height, 2)) return false;
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (samples != 2 || !(program_ = program::Link(vertex, fragment, "space: focus"))) return false;
    glUseProgram(program_);
    glUniform1i(glGetUniformLocation(program_, "atlas"), 0);
    regions_ = glGetUniformLocation(program_, "regions[0]");
    extent_ = glGetUniformLocation(program_, "extent");
    base_ = glGetUniformLocation(program_, "base");
    tile_ = glGetUniformLocation(program_, "tile");
    feather_ = glGetUniformLocation(program_, "feather");
    slot_ = glGetUniformLocation(program_, "slot");
    label_ = glGetUniformLocation(program_, "label");
    labelSlot_ = glGetUniformLocation(program_, "labelSlot");
    glUseProgram(0);
    return glGetError() == GL_NO_ERROR;
}

Pass::~Pass() { if (program_) glDeleteProgram(program_); }

bool Pass::Draw(GLuint destination, const meshgpu::Renderer &renderer, const std::vector<world::Draw> &draws,
                const meshgpu::Eye eyes[2], const float light[3], const Centres *target) {
    const int w = eyes[0].w, h = eyes[0].h;
    if (w <= 0 || h <= 0 || eyes[1].w != w || eyes[1].h != h || !program_ || !destination) return false;
    // Keep the full-resolution core at both steps. The 2048 pressure
    // step shades a 1024 peripheral view inside the existing atlas.
    const int base = std::max(w,h) <= 2048 ? 1024 : kBase;
    const double scale = std::min(1., double(base) / std::max(w,h));
    const int bw = std::max(1, int(std::round(w*scale))), bh = std::max(1, int(std::round(h*scale)));
    meshgpu::Eye views[6];
    Crop tiles[2]{};
    bool detail = target && eyes[0].sees && eyes[1].sees;
    for (int e : {0,1}) {
        auto &b = views[e];
        b = eyes[e];
        b.x = e*bw, b.y = 0, b.w = bw, b.h = bh;
        if (detail) {
            tiles[e] = Project(b.clip, w, h, target->at[e]);
            detail = tiles[e].any();
        }
    }
    int count = 2;
    TextCrop label;
    if (detail) {
        label = TextRegion(draws,eyes[0].clip,eyes[1].clip,w,h,tiles);
        auto extra = [&](int e, Crop c, int x) {
            auto &fine = views[count++];
            fine = eyes[e];
            fine.x = x, fine.y = bh, fine.w = c.w, fine.h = c.h;
            fine.clip = Remap(fine.clip, w, h, c);
        };
        for (int e : {0,1}) extra(e,tiles[e],e*kTileWidth);
        if (label.any()) for (int e : {0,1}) extra(e,label.eye[e],2*kTileWidth+e*kTextWidth);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, scratch_.fbo);
    // Both active extents get a fresh clear, including the sampling apron.
    // Let a tiling GPU skip loading old pixels outside a partial clear.
    const GLenum colour = GL_COLOR_ATTACHMENT0;
    gl_.glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &colour);
    renderer.Draw(draws, views, count, light);
    const GLenum depth = GL_DEPTH_ATTACHMENT;
    gl_.glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &depth);
    glBindFramebuffer(GL_FRAMEBUFFER, destination);
    gl_.glDiscardFramebufferEXT(GL_FRAMEBUFFER, 1, &colour);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 2*w + 2, h + 2);
    glClearColor(0, 0, 0, 0);
#ifdef FRAMESPACE_VRS_LAB
    if (vrs::fullClear) glDisable(GL_SCISSOR_TEST);
#endif
    glClear(GL_COLOR_BUFFER_BIT);
#ifdef FRAMESPACE_VRS_LAB
    glEnable(GL_SCISSOR_TEST);
#endif
    glUseProgram(program_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, scratch_.colour);
    bool sampled = false;
    for (int e : {0,1}) {
        if (!eyes[e].sees) continue;
        float boxes[kColumns * 4];
        int count = 0;
        for (auto r : Occupied(eyes[e].clip,w,h,draws)) {
            if (!r.any()) continue;
            float *v = boxes + 4 * count++;
            v[0] = 2.f*r.x/w-1, v[1] = 2.f*r.y/h-1;
            v[2] = 2.f*(r.x+r.w)/w-1, v[3] = 2.f*(r.y+r.h)/h-1;
        }
        if (!count) continue;
        glUniform4fv(regions_, count, boxes);
        glScissor(e*w, 0, w, h);
        glViewport(e*w, 0, w, h);
        glUniform4f(extent_, e*w, 0, float(bw)/w, float(bh)/h);
        glUniform4f(base_, e*bw, 0, bw, bh);
        glUniform4f(slot_, e*kTileWidth, bh, 1.f/width, 1.f/height);
        if (detail) {
            const auto &c = tiles[e];
            glUniform4f(tile_, c.x, c.y, c.w, c.h);
            glUniform4f(feather_, c.x ? c.x+kGuard : -kFeather, c.y ? c.y+kGuard : -kFeather,
                        c.x+c.w == w ? w+kFeather : c.x+c.w-kGuard, c.y+c.h == h ? h+kFeather : c.y+c.h-kGuard);
        } else glUniform4f(feather_, 0, 0, 0, 0);
        const Crop &text = label.eye[e];
        glUniform4f(label_, text.x, text.y, text.w, text.h);
        glUniform2f(labelSlot_, 2*kTileWidth+e*kTextWidth, bh);
        glDrawArrays(GL_TRIANGLES, 0, 6 * count);
        sampled = true;
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    if (sampled) {
        // Flush Mesa Gallium/Zink's fragment sampler view on unit 0 so the
        // next frame's untextured draws into scratch_.fbo cannot trip a
        // render-target feedback loop.
        glScissor(0, 0, 0, 0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glDisable(GL_SCISSOR_TEST);
    glUseProgram(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (glGetError() != GL_NO_ERROR) return false;
    if (label.any()) ++textPairs;
    if (detail) ++pairs; else ++baseOnly;
    return true;
}

}  // namespace focus
