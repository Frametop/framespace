// Offscreen targets for the stereo renderer and its GPU tests.
#pragma once
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

namespace rendertarget {

// The GPU's extra calls, all there or none.
struct Gl {
#define FT_CALL(type, name) type name = reinterpret_cast<type>(eglGetProcAddress(#name))
    FT_CALL(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC, glRenderbufferStorageMultisampleEXT);
    FT_CALL(PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC, glFramebufferTexture2DMultisampleEXT);
    FT_CALL(PFNGLDISCARDFRAMEBUFFEREXTPROC, glDiscardFramebufferEXT);
#undef FT_CALL
    bool all() const {
        return glRenderbufferStorageMultisampleEXT && glFramebufferTexture2DMultisampleEXT && glDiscardFramebufferEXT;
    }
};

// What the live sheet draws into: both eyes' pictures, several samples a pixel.
struct Target {
    Target() = default;
    Target(const Target &) = delete;
    Target &operator=(const Target &) = delete;
    GLuint fbo = 0, colour = 0, depth = 0;
    bool Make(const Gl &gl, int w, int h, int samples) {
        glGenTextures(1, &colour);
        glBindTexture(GL_TEXTURE_2D, colour);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (samples == 1) {
            glGenFramebuffers(1, &fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colour, 0);
            return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        }
        glGenRenderbuffers(1, &depth);
        glBindRenderbuffer(GL_RENDERBUFFER, depth);
        gl.glRenderbufferStorageMultisampleEXT(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8_OES, w, h);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        gl.glFramebufferTexture2DMultisampleEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colour, 0, samples);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
        return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    ~Target() { glDeleteFramebuffers(1, &fbo), glDeleteRenderbuffers(1, &depth), glDeleteTextures(1, &colour); }
};

}  // namespace rendertarget
