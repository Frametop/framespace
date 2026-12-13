// framespace's renderer (meshgpu.h).
#include "meshgpu.h"

#include <GLES2/gl2ext.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#ifdef FRAMESPACE_VRS_LAB
#include "vrs/lab.h"
#endif

namespace meshgpu {

namespace {

// The renderer and each client's uploads share a GL context. Keep a
// prior draw's errors out of another client's upload result.
void BeforeUpload() {
    for (int i = 0; i < 16; ++i) {
        const GLenum error = glGetError();
        if (error == GL_NO_ERROR) break;
        std::fprintf(stderr, "space: GL error 0x%x before GPU upload\n", error);
    }
}

GLuint Pixel(const uint8_t rgba[4]) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return t;
}

// Draws go to an eye's part of the picture, and no further: not into the other eye's.
void View(const Eye &eye) {
    glViewport(eye.x, eye.y, eye.w, eye.h);
    glScissor(eye.x, eye.y, eye.w, eye.h);
}

bool PowerOfTwo(int n) { return n > 0 && (n & (n - 1)) == 0; }

}  // namespace

bool Renderer::Init(const char *who, float textBias) {
    who_ = who;
    textBias_ = textBias;
    const char *ext = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
    if (!ext || !std::strstr(ext, "GL_OES_element_index_uint"))
        return std::fprintf(stderr, "%s: the GPU has no GL_OES_element_index_uint\n", who), false;
    anyMips_ = std::strstr(ext, "GL_OES_texture_npot") != nullptr;
    if (std::strstr(ext, "GL_EXT_texture_filter_anisotropic")) glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &aniso_), aniso_ = std::min(aniso_, 4.f);
    for (int kind = 0; kind < program::kKinds; ++kind)
        if (!programs_[kind].Make(kind, who)) return false;
    const uint8_t white[4] = {255, 255, 255, 255}, flat[4] = {128, 128, 255, 255};
    white_ = Pixel(white), flat_ = Pixel(flat);
    return true;
}

void Renderer::Done() {
    for (auto &m : meshes_) glDeleteBuffers(1, &m.second.vbo), glDeleteBuffers(1, &m.second.ibo);
    for (auto &t : textures_) glDeleteTextures(1, &t.second);
    meshes_.clear(), textures_.clear();
    if (white_) glDeleteTextures(1, &white_), glDeleteTextures(1, &flat_);
    for (program::Program &p : programs_) p.Done();
    white_ = flat_ = 0;
}

uint32_t Renderer::Mesh(const world::MeshData &m) {
    BeforeUpload();
    const size_t n = m.pos.size() / 3;
    std::vector<float> v(n * 8);
    for (size_t i = 0; i < n; ++i) {
        std::memcpy(&v[i * 8], &m.pos[i * 3], 12);
        std::memcpy(&v[i * 8 + 3], &m.nrm[i * 3], 12);
        std::memcpy(&v[i * 8 + 6], &m.uv[i * 2], 8);
    }
    GpuMesh g;
    glGenBuffers(1, &g.vbo), glGenBuffers(1, &g.ibo);
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.size() * 4), v.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(m.idx.size() * 4), m.idx.data(), GL_STATIC_DRAW);
    if (glGetError() != GL_NO_ERROR) {
        glDeleteBuffers(1, &g.vbo), glDeleteBuffers(1, &g.ibo);
        return 0;
    }
#ifdef FRAMESPACE_VRS_LAB
    vrs::geometry[next_] = m;
#endif
    meshes_[next_] = g;
    return next_++;
}

uint32_t Renderer::Texture(const world::TextureData &t) {
    const auto id = Begin(t.width, t.height);
    if (id && Rows(id, t.width, 0, t.height, t.rgba.data()) && Finish(id, t.width, t.height)) return id;
    if (id) FreeTexture(id);
    return 0;
}

uint32_t Renderer::Begin(int width, int height) {
    BeforeUpload();
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    if (!id || glGetError() != GL_NO_ERROR) {
        glDeleteTextures(1, &id);
        return 0;
    }
    textures_[next_] = id;
    return next_++;
}

bool Renderer::Rows(uint32_t handle, int width, int y, int count, const uint8_t *pixels) {
    BeforeUpload();
    glBindTexture(GL_TEXTURE_2D, textures_.at(handle));
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y, width, count, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    return glGetError() == GL_NO_ERROR;
}

bool Renderer::Finish(uint32_t handle, int width, int height) {
    BeforeUpload();
    glBindTexture(GL_TEXTURE_2D, textures_.at(handle));
    // Smaller copies for seeing it from further off, or text crawls as the head moves. GLES 2 makes
    // them only for a power-of-two texture; a newer GPU's for any. Only a power-of-two one repeats.
    const bool pot = PowerOfTwo(width) && PowerOfTwo(height), mips = pot || anyMips_;
    if (mips) glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    if (mips && aniso_ > 1) glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso_);   // sharp on a slant too
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, pot ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, pot ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    return glGetError() == GL_NO_ERROR;
}

void Renderer::FreeMesh(uint32_t handle) {
    auto it = meshes_.find(handle);
    if (it == meshes_.end()) return;
    glDeleteBuffers(1, &it->second.vbo), glDeleteBuffers(1, &it->second.ibo);
#ifdef FRAMESPACE_VRS_LAB
    vrs::geometry.erase(handle);
#endif
    meshes_.erase(it);
}

void Renderer::FreeTexture(uint32_t handle) {
    auto it = textures_.find(handle);
    if (it == textures_.end()) return;
    glDeleteTextures(1, &it->second);
    textures_.erase(it);
}

int Renderer::Kind(const drawlist::Item &it) const {
    const world::Material &m = it.draw->mats[it.part];
    const bool lit = !(m.m.flags & FT_MAT_UNLIT), maps = m.emissive || (lit && (m.normal || m.mr));
    return (lit ? program::kLit : 0) | (it.cut ? program::kCut : 0) | (maps ? program::kMaps : 0);
}

void Renderer::Place(const program::Program &p, const world::Draw &d) const {
    float w[16];
    math34::ToGL(d.world, w);
    glUniformMatrix4fv(p.uWorld, 1, GL_FALSE, w);
    if (p.uNormal >= 0) {
        math34::M inv;
        math34::Inverse(d.world, inv);
        // the inverse's transpose, column-major
        const float nm[9] = {inv.m[0], inv.m[1], inv.m[2], inv.m[4], inv.m[5], inv.m[6], inv.m[8], inv.m[9], inv.m[10]};
        glUniformMatrix3fv(p.uNormal, 1, GL_FALSE, nm);
    }
    if (p.uScene >= 0) {
        float sc[16];
        math34::ToGL(d.sceneInverse, sc);
        glUniformMatrix4fv(p.uScene, 1, GL_FALSE, sc);
        glUniform3fv(p.uSceneLo, 1, d.clipLo), glUniform3fv(p.uSceneHi, 1, d.clipHi);
    }
    glUniform3f(p.uGlow, d.hover, d.press, std::max(d.reach, 1e-3f)), glUniform3fv(p.uSpot, 1, d.spot);
}

void Renderer::Dress(const program::Program &p, int kind, const drawlist::Item &it) const {
    const world::Material &m = it.draw->mats[it.part];
    glUniform4fv(p.uBase, 1, m.m.base);
    glUniform3fv(p.uEmissive, 1, m.m.emissive);
    glUniform4f(p.uPbr, m.m.metallic, m.m.roughness, m.normal ? m.m.normal_scale : 0.f, m.m.cutoff);
    glUniform4f(p.uLook, (m.m.flags & FT_MAT_TEXT) ? textBias_ : 0.f, (m.m.flags & FT_MAT_MASK) ? 1.f : 0.f, it.draw->opacity, it.blend ? 1.f : 0.f);
    auto tex = [&](GLenum unit, uint32_t h, GLuint fallback) {
        const auto t = textures_.find(h);
        glActiveTexture(unit), glBindTexture(GL_TEXTURE_2D, t == textures_.end() ? fallback : t->second);
    };
    tex(GL_TEXTURE0, m.base, white_);
    if (kind & program::kMaps) tex(GL_TEXTURE1, m.emissive, white_), tex(GL_TEXTURE2, m.normal, flat_), tex(GL_TEXTURE3, m.mr, white_);
    if (m.m.flags & FT_MAT_DOUBLE_SIDED) glDisable(GL_CULL_FACE);
    else glEnable(GL_CULL_FACE);
    if (it.blend) {
        glEnable(GL_BLEND), glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
    } else {
        glDisable(GL_BLEND), glDepthMask(GL_TRUE);
    }
}

void Renderer::Draw(const std::vector<world::Draw> &draws, const Eye *eyes, int count, const float light[3]) const {
    glClearColor(0, 0, 0, 0), glClearDepthf(1);
    glDepthMask(GL_TRUE);
    // clear what's drawn to and a little round it (a sheet's picture is sampled to its edge)
    int x0 = eyes[0].x, y0 = eyes[0].y, x1 = x0 + eyes[0].w, y1 = y0 + eyes[0].h;
    for (int e = 1; e < count; ++e) {
        x0 = std::min(x0, eyes[e].x), x1 = std::max(x1, eyes[e].x + eyes[e].w);
        y0 = std::min(y0, eyes[e].y), y1 = std::max(y1, eyes[e].y + eyes[e].h);
    }
    glEnable(GL_SCISSOR_TEST);
    glScissor(x0 - 2, y0 - 2, x1 - x0 + 4, y1 - y0 + 4);
#ifdef FRAMESPACE_VRS_LAB
    if (vrs::fullClear) glDisable(GL_SCISSOR_TEST);
#endif
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
#ifdef FRAMESPACE_VRS_LAB
    glEnable(GL_SCISSOR_TEST);
#endif
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    for (GLuint a = 0; a < 3; ++a) glEnableVertexAttribArray(a);
    glCullFace(GL_BACK);
    for (int e = 0; e < count; ++e) {
        const Eye &eye = eyes[e];
        if (!eye.sees) continue;
        View(eye);
        glFrontFace(eye.topFirst ? GL_CW : GL_CCW);
        bool told[program::kKinds] = {};   // which programs know this eye
        const program::Program *current = nullptr;
        const world::Draw *placed = nullptr;
        uint32_t bound = 0;
        for (const drawlist::Item &it : drawlist::For(draws, eye.clip, eye.at)) {
            const auto gm = meshes_.find(it.draw->mesh);
            if (gm == meshes_.end()) continue;
            const int kind = Kind(it);
            const program::Program &p = programs_[kind];
            if (current != &p) glUseProgram(p.id), current = &p, placed = nullptr;
            if (!told[kind]) {
                glUniformMatrix4fv(p.uClip, 1, GL_FALSE, eye.clip.m);
                glUniform3fv(p.uEye, 1, eye.at), glUniform3fv(p.uLight, 1, light);
                told[kind] = true;
            }
            if (bound != it.draw->mesh) {
                glBindBuffer(GL_ARRAY_BUFFER, gm->second.vbo);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gm->second.ibo);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void *>(0));
                glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void *>(12));
                glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void *>(24));
                bound = it.draw->mesh;
            }
            if (placed != it.draw) Place(p, *it.draw), placed = it.draw;
            Dress(p, kind, it);
            const ft_part &part = it.draw->parts[it.part];
            glDrawElements(GL_TRIANGLES, GLsizei(part.count), GL_UNSIGNED_INT, reinterpret_cast<void *>(uintptr_t(part.first) * 4));
        }
    }
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_BLEND), glDisable(GL_CULL_FACE), glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glFrontFace(GL_CCW);
    for (GLuint a = 0; a < 3; ++a) glDisableVertexAttribArray(a);
}

}  // namespace meshgpu
