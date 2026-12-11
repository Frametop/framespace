// ft-space's renderer (DESIGN.md): apps' meshes and textures on the GPU, and every scene drawn
// in one pass with one depth buffer, physically based lite (base colour and texture, metallic
// and roughness, emissive, a normal map, opacity, cut-out, unlit). GLES 2 with 32-bit indices.
// The context is the caller's, and so is the framebuffer it draws into.
#pragma once

#include "../avatar/view/viewmath.h"
#include "world.h"

#include <GLES2/gl2.h>

#include <map>

namespace meshgpu {

// One eye's view: the room -> clip space (top in the first row, or GL's way up), where the eye
// is, and the viewport it draws into.
struct Eye {
    viewmath::Mat4 clip;
    float at[3];
    int x = 0, y = 0, w = 0, h = 0;
    bool sees = true;
    bool topFirst = true;   // the clip turns the picture over: front faces wind the other way
};

class Renderer : public world::Gpu {
public:
    // False with a line on stderr starting with `who` when the GPU can't.
    bool Init(const char *who);
    void Done();

    uint32_t Mesh(const world::MeshData &m) override;
    uint32_t Texture(const world::TextureData &t) override;
    void FreeMesh(uint32_t handle) override;
    void FreeTexture(uint32_t handle) override;

    // Clears the eyes' parts of the framebuffer bound (colour to clear, depth) and draws `draws` for each eye:
    // what's solid first, then what's see-through, farthest first. `holes` (triangles in the room, nine
    // numbers each) are drawn clear: nothing shows behind them (veil.h).
    void Draw(const std::vector<world::Draw> &draws, const Eye *eyes, int count, const float light[3], const std::vector<float> &holes = {}) const;

private:
    struct GpuMesh {
        GLuint vbo = 0, ibo = 0;
    };
    GLuint holeProg_ = 0, holeVbo_ = 0;
    GLint holeClip_ = -1;
    GLuint prog_ = 0, white_ = 0, flat_ = 0;
    GLint uWorld_ = -1, uNormal_ = -1, uClip_ = -1, uEye_ = -1, uLight_ = -1, uBase_ = -1, uEmissive_ = -1, uPbr_ = -1, uLook_ = -1;
    GLint uGlow_ = -1, uSpot_ = -1, uScene_ = -1, uSceneLo_ = -1, uSceneHi_ = -1;
    GLint tBase_ = -1, tEmissive_ = -1, tNormal_ = -1, tMr_ = -1;
    bool anyMips_ = false;   // makes mipmaps for a texture of any size
    float aniso_ = 1;        // samples along the slant of a texture seen on one
    uint32_t next_ = 1;
    std::map<uint32_t, GpuMesh> meshes_;
    std::map<uint32_t, GLuint> textures_;
    const char *who_ = "space";
};

}  // namespace meshgpu
