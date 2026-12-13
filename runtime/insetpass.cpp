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
uniform float border;
out vec4 colour;
void main() {
    vec2 size = vec2(textureSize(fine,0)) * vec2(.5,1.);
    vec2 p = mod(gl_FragCoord.xy,size);
    vec2 d = min(p,size-p);
    vec4 fg = texelFetch(fine,ivec2(gl_FragCoord.xy),0);
    float weight = smoothstep(2.,border,min(d.x,d.y));
    colour = fg.a < .999 ? vec4(0.) : fg * weight;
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
    glUniform1f(glGetUniformLocation(program_,"border"),float(feather));
    return glGetError() == GL_NO_ERROR;
}

Pass::~Pass() { if (program_) glDeleteProgram(program_); }

bool Pass::Draw(GLuint destination, const meshgpu::Renderer &renderer, const std::vector<world::Draw> &draws,
                const meshgpu::Eye eyes[2], const float light[3]) {
    glBindFramebuffer(GL_FRAMEBUFFER,scratch_.fbo);
    renderer.Draw(draws,eyes,2,light);
    const GLenum depth = GL_DEPTH_ATTACHMENT;
    gl_.glDiscardFramebufferEXT(GL_FRAMEBUFFER,1,&depth);
    glBindFramebuffer(GL_FRAMEBUFFER,destination);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glViewport(0,0,2*width,height);
    glUseProgram(program_);
    glBindTexture(GL_TEXTURE_2D,scratch_.colour);
    glDrawArrays(GL_TRIANGLES,0,3);
    glBindTexture(GL_TEXTURE_2D,0);
    return glGetError() == GL_NO_ERROR;
}
} // namespace inset
