// ft-space's shaders (meshgpu.h): one program for each kind of thing drawn, so that what's plain
// isn't drawn with what only some need. The context is the caller's.
#pragma once

#include <GLES2/gl2.h>

namespace program {

// What a kind does, or'd together.
enum : int {
    kLit = 1,    // lit by the room, physically based; or flat: its colour as it is
    kCut = 2,    // each pixel may be left out: outside the thing's scene, or cut out by its picture. Not for
                 // everything: with it the GPU can't tell what's hidden before it has worked the pixels out
    kMaps = 4,   // pictures for more than its colour: what it gives off, its bumps, its metal and roughness
    kKinds = 8,
};

struct Program {
    GLuint id = 0;
    // (-1: a kind that doesn't have it)
    GLint uWorld = -1, uNormal = -1, uClip = -1, uEye = -1, uLight = -1, uBase = -1, uEmissive = -1, uPbr = -1, uLook = -1;
    GLint uGlow = -1, uSpot = -1, uScene = -1, uSceneLo = -1, uSceneHi = -1;

    // Attributes 0 position, 1 normal, 2 texture place. False with a line on stderr starting with `who`.
    bool Make(int kind, const char *who);
    void Done();
};

// The program that draws nothing but depth: attribute 0 position, uniforms uClip, uEye and uNearer. 0 with a line on stderr.
GLuint Hand(const char *who);

}  // namespace program
