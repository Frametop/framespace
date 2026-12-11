// ft-space's renderer (DESIGN.md): apps' meshes and textures on the GPU, and every scene drawn
// in one pass with one depth buffer, physically based lite (base colour and texture, metallic
// and roughness, emissive, a normal map, opacity, cut-out, unlit). GLES 2 with 32-bit indices.
// The context is the caller's, and so is the framebuffer it draws into.
#pragma once

#include "../avatar/view/viewmath.h"
#include "drawlist.h"
#include "program.h"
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

    // A mesh's outermost points (corners.h), its own space; null when there's no such mesh.
    const std::vector<float> *Corners(uint32_t mesh) const;

    // Clears the eyes' parts of the framebuffer bound (colour to clear, depth) and draws `draws` for each eye
    // (drawlist.h).
    void Draw(const std::vector<world::Draw> &draws, const Eye *eyes, int count, const float light[3]) const;
    // The same, but only what's `nearer` metres or more in front of `hands` (triangles in the room,
    // nine numbers each), where an eye sees them, and only what's solid (front.h).
    void Front(const std::vector<world::Draw> &draws, const Eye *eyes, int count, const float light[3], const std::vector<float> &hands, float nearer) const;

private:
    struct GpuMesh {
        GLuint vbo = 0, ibo = 0;
        std::vector<float> corners;
    };
    void Clear(const Eye *eyes, int count, float depth) const;
    void Hands(const std::vector<float> &hands, float nearer, const Eye *eyes, int count) const;
    void Things(const std::vector<world::Draw> &draws, const Eye *eyes, int count, const float light[3], bool solid) const;
    int Kind(const drawlist::Item &it) const;                            // which program draws it
    void Place(const program::Program &p, const world::Draw &d) const;   // where a thing is, and how lit up
    void Dress(const program::Program &p, int kind, const drawlist::Item &it) const;   // a part's material

    GLuint handProg_ = 0, handVbo_ = 0;
    GLint handClip_ = -1, handEye_ = -1, handNearer_ = -1;
    program::Program programs_[program::kKinds];
    GLuint white_ = 0, flat_ = 0;
    bool anyMips_ = false;   // makes mipmaps for a texture of any size
    float aniso_ = 1;        // samples along the slant of a texture seen on one
    uint32_t next_ = 1;
    std::map<uint32_t, GpuMesh> meshes_;
    std::map<uint32_t, GLuint> textures_;
    const char *who_ = "space";
};

}  // namespace meshgpu
