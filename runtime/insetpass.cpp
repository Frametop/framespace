#include "insetpass.h"

namespace inset {
namespace {
const char *vertex = R"(#version 300 es
void main() {
    gl_Position = vec4(gl_VertexID == 1 ? 3. : -1., gl_VertexID == 2 ? 3. : -1., 0., 1.);
}
)";

// Never punch a hole in the independently latched base. Replace opaque
// samples only, including glass over an opaque background. Compositing
// standalone translucent content twice would change its opacity.
const char *fragment = R"(#version 300 es
precision highp float;
uniform highp sampler2D fine;
uniform vec3 eye[2];
uniform vec3 direction[2];
uniform vec2 fade;
uniform bool debugInset;
out vec4 colour;
void main() {
    float w = float(textureSize(fine,0).x)*.5;
    int i = gl_FragCoord.x >= w ? 1 : 0;
    vec2 p = gl_FragCoord.xy - vec2(float(i)*w,0.);
    vec3 ray = normalize(vec3(p-eye[i].xy,eye[i].z));
    float alignment = dot(ray,direction[i]);
    if (debugInset) {
        colour = vec4(0.,1.,1.,step(fade.y,alignment));
        return;
    }
    vec4 fg = texelFetch(fine,ivec2(gl_FragCoord.xy),0);
    // The compositor samples a gamma-encoded texture. Scaling those RGB
    // bytes by the feather before decoding darkens even a constant field.
    // Submit straight colour and let the compositor apply coverage once.
    float weight = smoothstep(fade.x,fade.y,alignment);
    colour = vec4(fg.rgb / max(fg.a,1./255.), fg.a < .999 ? 0. : weight);
}
)";
} // namespace

bool Pass::Make() {
    if (!gl_.all()) return false;
    GLint limit = 0;
    glGetIntegerv(GL_MAX_SAMPLES_EXT,&limit);
    if (limit < 2 || !scratch_.Make(gl_,2*width,height,limit >= 4 ? 4 : 2)) return false;
    glGetIntegerv(GL_SAMPLES,&samples);
    if (samples < 2 || samples > 4 || !(program_ = program::Link(vertex,fragment,"space: inset"))) return false;
    glUseProgram(program_);
    glUniform1i(glGetUniformLocation(program_,"fine"),0);
    eye_ = glGetUniformLocation(program_,"eye[0]");
    direction_ = glGetUniformLocation(program_,"direction[0]");
    fade_ = glGetUniformLocation(program_,"fade");
    debug_ = glGetUniformLocation(program_,"debugInset");
    if (eye_ < 0 || direction_ < 0 || fade_ < 0 || debug_ < 0) return false;
    return glGetError() == GL_NO_ERROR;
}

Pass::~Pass() { if (program_) glDeleteProgram(program_); }

bool Pass::Draw(GLuint destination, const meshgpu::Renderer &renderer, const std::vector<world::Draw> &draws,
                const meshgpu::Eye eyes[2], const float light[3], const Mask &mask, bool debug) {
    if (mask.radius < gaze::kDegree) return false;
    glBindFramebuffer(GL_FRAMEBUFFER,scratch_.fbo);
    renderer.Draw(draws,eyes,2,light);
    const GLenum depth = GL_DEPTH_ATTACHMENT;
    gl_.glDiscardFramebufferEXT(GL_FRAMEBUFFER,1,&depth);
    glBindFramebuffer(GL_FRAMEBUFFER,destination);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glViewport(0,0,2*width,height);
    glUseProgram(program_);
    glUniform1i(debug_,debug);
    glUniform3fv(eye_,2,mask.eye);
    glUniform3fv(direction_,2,mask.direction);
    glUniform2f(fade_,float(std::cos(mask.radius)),float(std::cos(mask.core())));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,scratch_.colour);
    glDrawArrays(GL_TRIANGLES,0,3);
    glBindTexture(GL_TEXTURE_2D,0);
    // Mesa Gallium/Zink only updates fragment sampler views on a draw whose
    // shader declares a sampler. Flush unit 0 with a zero-pixel draw so the
    // next frame's untextured draws into scratch_.fbo cannot trip a feedback
    // loop and split the render pass per draw.
    glEnable(GL_SCISSOR_TEST);
    glScissor(0,0,0,0);
    glDrawArrays(GL_TRIANGLES,0,3);
    glDisable(GL_SCISSOR_TEST);
    return glGetError() == GL_NO_ERROR;
}
} // namespace inset
