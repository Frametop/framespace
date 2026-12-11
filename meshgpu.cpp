// ft-space's renderer (meshgpu.h).
#include "meshgpu.h"

#include <GLES2/gl2ext.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace meshgpu {

namespace {

const char *kVertex = R"(
precision highp float;
attribute vec3 aPos;
attribute vec3 aNrm;
attribute vec2 aUv;
uniform mat4 uWorld;
uniform mat3 uNormal;
uniform mat4 uClip;
uniform mat4 uScene;
varying vec3 vPos;
varying vec3 vNrm;
varying vec2 vUv;
varying vec3 vScene;
void main() {
    vec4 p = uWorld * vec4(aPos, 1.0);
    vPos = p.xyz;
    vScene = (uScene * p).xyz;
    vNrm = uNormal * aNrm;
    vUv = aUv;
    gl_Position = uClip * p;
}
)";

// uPbr: metallic, roughness, normal scale, cut-off. uLook: unlit, mask, opacity, see-through. uGlow: hover, press,
// the light's reach; uSpot its middle (world::Draw).
const char *kFragment = R"(
#extension GL_OES_standard_derivatives : enable
precision highp float;
varying vec3 vPos;
varying vec3 vNrm;
varying vec2 vUv;
varying vec3 vScene;
uniform vec3 uSceneLo;
uniform vec3 uSceneHi;
uniform vec3 uEye;
uniform vec3 uLight;
uniform vec4 uBase;
uniform vec3 uEmissive;
uniform vec4 uPbr;
uniform vec4 uLook;
uniform vec3 uGlow;
uniform vec3 uSpot;
uniform sampler2D tBase;
uniform sampler2D tEmissive;
uniform sampler2D tNormal;
uniform sampler2D tMr;
const float PI = 3.14159265;
vec3 lin(vec3 c) { return pow(c, vec3(2.2)); }
void main() {
    // only what's inside its scene's bounds (world::Bounds)
    if (any(lessThan(vScene, uSceneLo)) || any(greaterThan(vScene, uSceneHi))) discard;
    vec4 bt = texture2D(tBase, vUv);
    vec4 base = uBase * vec4(lin(bt.rgb), bt.a);
    float alpha = uLook.w > 0.5 ? base.a * uLook.z : 1.0;   // what's solid is solid, whatever its picture's alpha
    if (uLook.y > 0.5 && base.a < uPbr.w) discard;
    vec3 emissive = uEmissive * lin(texture2D(tEmissive, vUv).rgb);
    vec3 colour;
    if (uLook.x > 0.5) {
        colour = base.rgb + emissive;
    } else {
        vec3 n = normalize(vNrm);
        vec3 v = normalize(uEye - vPos);
        if (!gl_FrontFacing) n = -n;
        // a normal map, on a frame worked out from the screen-space derivatives
        vec3 tn = texture2D(tNormal, vUv).xyz * 2.0 - 1.0;
        if (uPbr.z > 0.0 && length(tn) > 0.5 && abs(tn.z) < 0.999) {
            vec3 dp1 = dFdx(vPos), dp2 = dFdy(vPos);
            vec2 du1 = dFdx(vUv), du2 = dFdy(vUv);
            vec3 t = dp1 * du2.y - dp2 * du1.y, b = dp2 * du1.x - dp1 * du2.x;
            float s = inversesqrt(max(dot(t, t), dot(b, b)) + 1e-12);
            n = normalize(mat3(t * s, b * s, n) * vec3(tn.xy * uPbr.z, tn.z));
        }
        vec4 mr = texture2D(tMr, vUv);
        float metal = clamp(uPbr.x * mr.b, 0.0, 1.0);
        float rough = clamp(uPbr.y * mr.g, 0.04, 1.0);
        vec3 l = normalize(uLight);
        vec3 h = normalize(l + v);
        float nl = max(dot(n, l), 0.0), nv = max(dot(n, v), 1e-3), nh = max(dot(n, h), 0.0), vh = max(dot(v, h), 0.0);
        vec3 f0 = mix(vec3(0.04), base.rgb, metal);
        float a = rough * rough, a2 = a * a;
        float d = a2 / (PI * pow(nh * nh * (a2 - 1.0) + 1.0, 2.0));
        float k = (rough + 1.0) * (rough + 1.0) / 8.0;
        float g = nv / (nv * (1.0 - k) + k) * nl / (nl * (1.0 - k) + k);
        vec3 f = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
        vec3 spec = d * g * f / (4.0 * nl * nv + 1e-4);
        vec3 diffuse = base.rgb * (1.0 - metal);
        // the room's light from above, a little warmer from below
        vec3 sky = vec3(0.62, 0.66, 0.72), ground = vec3(0.30, 0.27, 0.24);
        vec3 ambient = mix(ground, sky, n.y * 0.5 + 0.5);
        vec3 r = reflect(-v, n);
        vec3 env = mix(ground, sky, r.y * 0.5 + 0.5) * mix(1.0, 0.35, rough);
        vec3 fa = f0 + (max(vec3(1.0 - rough), f0) - f0) * pow(1.0 - nv, 5.0);
        colour = ambient * diffuse + env * fa + (diffuse + spec * PI) * nl * 1.6 + emissive;
    }
    // pointed at: brighter round the pointer, more so pressed, with a rim on what's lit. What's
    // clear is made less so, or a faint button's face couldn't show it.
    if (uGlow.x + uGlow.y > 0.0) {
        vec3 from = (vPos - uSpot) / uGlow.z;
        float spot = exp(-dot(from, from));
        float rim = uLook.x > 0.5 ? 0.0 : pow(1.0 - max(dot(normalize(vNrm), normalize(uEye - vPos)), 0.0), 2.0);
        float glow = uGlow.x * (0.07 + 0.30 * spot + 0.12 * rim) + uGlow.y * (0.06 + 0.14 * spot);
        colour = colour * (1.0 + 1.2 * glow) + vec3(glow);
        alpha += (1.0 - alpha) * glow * min(alpha * 24.0, 1.0);
    }
    colour = colour / (colour + vec3(0.9)) * 1.9;   // a soft shoulder: no hard clipping on highlights
    gl_FragColor = vec4(pow(clamp(colour, 0.0, 1.0), vec3(1.0 / 2.2)), alpha);
}
)";

// What hides what's behind it: depth, and no colour.
const char *kHoleVertex = R"(
precision highp float;
attribute vec3 aPos;
uniform mat4 uClip;
void main() { gl_Position = uClip * vec4(aPos, 1.0); }
)";
const char *kHoleFragment = R"(
precision mediump float;
void main() { gl_FragColor = vec4(0.0); }
)";

GLuint Compile(GLenum kind, const char *src, const char *who) {
    GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::fprintf(stderr, "%s: shader: %s\n", who, log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

// A program of the two, its attributes aPos, aNrm, aUv. 0 with a line on stderr.
GLuint Link(const char *vertex, const char *fragment, const char *who) {
    const GLuint vs = Compile(GL_VERTEX_SHADER, vertex, who), fs = Compile(GL_FRAGMENT_SHADER, fragment, who);
    if (!vs || !fs) return 0;
    const GLuint prog = glCreateProgram();
    glAttachShader(prog, vs), glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "aPos"), glBindAttribLocation(prog, 1, "aNrm"), glBindAttribLocation(prog, 2, "aUv");
    glLinkProgram(prog);
    glDeleteShader(vs), glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) return std::fprintf(stderr, "%s: the mesh shader doesn't link\n", who), glDeleteProgram(prog), 0;
    return prog;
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

bool PowerOfTwo(int n) { return n > 0 && (n & (n - 1)) == 0; }

}  // namespace

bool Renderer::Init(const char *who) {
    who_ = who;
    const char *ext = reinterpret_cast<const char *>(glGetString(GL_EXTENSIONS));
    if (!ext || !std::strstr(ext, "GL_OES_element_index_uint"))
        return std::fprintf(stderr, "%s: the GPU has no GL_OES_element_index_uint\n", who), false;
    anyMips_ = std::strstr(ext, "GL_OES_texture_npot") != nullptr;
    if (std::strstr(ext, "GL_EXT_texture_filter_anisotropic")) glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &aniso_), aniso_ = std::min(aniso_, 4.f);
    prog_ = Link(kVertex, kFragment, who), holeProg_ = Link(kHoleVertex, kHoleFragment, who);
    if (!prog_ || !holeProg_) return false;
    holeClip_ = glGetUniformLocation(holeProg_, "uClip");
    glGenBuffers(1, &holeVbo_);
    uWorld_ = glGetUniformLocation(prog_, "uWorld"), uNormal_ = glGetUniformLocation(prog_, "uNormal"), uClip_ = glGetUniformLocation(prog_, "uClip");
    uEye_ = glGetUniformLocation(prog_, "uEye"), uLight_ = glGetUniformLocation(prog_, "uLight"), uBase_ = glGetUniformLocation(prog_, "uBase");
    uEmissive_ = glGetUniformLocation(prog_, "uEmissive"), uPbr_ = glGetUniformLocation(prog_, "uPbr"), uLook_ = glGetUniformLocation(prog_, "uLook");
    uGlow_ = glGetUniformLocation(prog_, "uGlow"), uSpot_ = glGetUniformLocation(prog_, "uSpot");
    uScene_ = glGetUniformLocation(prog_, "uScene"), uSceneLo_ = glGetUniformLocation(prog_, "uSceneLo"), uSceneHi_ = glGetUniformLocation(prog_, "uSceneHi");
    tBase_ = glGetUniformLocation(prog_, "tBase"), tEmissive_ = glGetUniformLocation(prog_, "tEmissive");
    tNormal_ = glGetUniformLocation(prog_, "tNormal"), tMr_ = glGetUniformLocation(prog_, "tMr");
    const uint8_t white[4] = {255, 255, 255, 255}, flat[4] = {128, 128, 255, 255};
    white_ = Pixel(white), flat_ = Pixel(flat);
    return true;
}

void Renderer::Done() {
    for (auto &m : meshes_) glDeleteBuffers(1, &m.second.vbo), glDeleteBuffers(1, &m.second.ibo);
    for (auto &t : textures_) glDeleteTextures(1, &t.second);
    meshes_.clear(), textures_.clear();
    if (white_) glDeleteTextures(1, &white_), glDeleteTextures(1, &flat_);
    if (prog_) glDeleteProgram(prog_);
    if (holeProg_) glDeleteProgram(holeProg_), glDeleteBuffers(1, &holeVbo_);
    holeProg_ = holeVbo_ = prog_ = white_ = flat_ = 0;
}

uint32_t Renderer::Mesh(const world::MeshData &m) {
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
    meshes_[next_] = g;
    return next_++;
}

uint32_t Renderer::Texture(const world::TextureData &t) {
    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, t.width, t.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, t.rgba.data());
    // Smaller copies for seeing it from further off, or text crawls as the head moves. GLES 2 makes
    // them only for a power-of-two texture; a newer GPU's for any. Only a power-of-two one repeats.
    const bool pot = PowerOfTwo(t.width) && PowerOfTwo(t.height), mips = pot || anyMips_;
    if (mips) glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    if (mips && aniso_ > 1) glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, aniso_);   // sharp on a slant too
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, pot ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, pot ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    if (glGetError() != GL_NO_ERROR) {
        glDeleteTextures(1, &id);
        return 0;
    }
    textures_[next_] = id;
    return next_++;
}

void Renderer::FreeMesh(uint32_t handle) {
    auto it = meshes_.find(handle);
    if (it == meshes_.end()) return;
    glDeleteBuffers(1, &it->second.vbo), glDeleteBuffers(1, &it->second.ibo);
    meshes_.erase(it);
}

void Renderer::FreeTexture(uint32_t handle) {
    auto it = textures_.find(handle);
    if (it == textures_.end()) return;
    glDeleteTextures(1, &it->second);
    textures_.erase(it);
}

void Renderer::Draw(const std::vector<world::Draw> &draws, const Eye *eyes, int count, const float light[3], const std::vector<float> &holes) const {
    glClearColor(0, 0, 0, 0);
    glDepthMask(GL_TRUE);
    // clear what's drawn to and a little round it (a sheet's picture is sampled to its edge)
    int x0 = eyes[0].x, y0 = eyes[0].y, x1 = x0 + eyes[0].w, y1 = y0 + eyes[0].h;
    for (int e = 1; e < count; ++e) {
        x0 = std::min(x0, eyes[e].x), x1 = std::max(x1, eyes[e].x + eyes[e].w);
        y0 = std::min(y0, eyes[e].y), y1 = std::max(y1, eyes[e].y + eyes[e].h);
    }
    glEnable(GL_SCISSOR_TEST);
    glScissor(x0 - 2, y0 - 2, x1 - x0 + 4, y1 - y0 + 4);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    if (!holes.empty()) {
        glUseProgram(holeProg_);
        glDisable(GL_CULL_FACE), glDisable(GL_BLEND);
        glBindBuffer(GL_ARRAY_BUFFER, holeVbo_);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(holes.size() * 4), holes.data(), GL_STREAM_DRAW);
        glEnableVertexAttribArray(0);
        glDisableVertexAttribArray(1), glDisableVertexAttribArray(2);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, nullptr);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        for (int e = 0; e < count; ++e) {
            if (!eyes[e].sees) continue;
            glViewport(eyes[e].x, eyes[e].y, eyes[e].w, eyes[e].h);
            glScissor(eyes[e].x, eyes[e].y, eyes[e].w, eyes[e].h);
            glUniformMatrix4fv(holeClip_, 1, GL_FALSE, eyes[e].clip.m);
            glDrawArrays(GL_TRIANGLES, 0, GLsizei(holes.size() / 3));
        }
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    glUseProgram(prog_);
    // (scissored, so what reaches past one eye's half stays out of the other's)
    glUniform1i(tBase_, 0), glUniform1i(tEmissive_, 1), glUniform1i(tNormal_, 2), glUniform1i(tMr_, 3);
    glUniform3fv(uLight_, 1, light);
    for (GLuint a = 0; a < 3; ++a) glEnableVertexAttribArray(a);

    auto tex = [&](uint32_t h, GLuint fallback) {
        auto it = textures_.find(h);
        return it == textures_.end() ? fallback : it->second;
    };
    for (int e = 0; e < count; ++e) {
        const Eye &eye = eyes[e];
        if (!eye.sees) continue;
        glViewport(eye.x, eye.y, eye.w, eye.h);
        glScissor(eye.x, eye.y, eye.w, eye.h);
        glUniformMatrix4fv(uClip_, 1, GL_FALSE, eye.clip.m);
        glUniform3fv(uEye_, 1, eye.at);
        glFrontFace(eye.topFirst ? GL_CW : GL_CCW);
        glCullFace(GL_BACK);
        // solid parts in any order; see-through ones farthest first, over them
        struct Item {
            const world::Draw *d;
            size_t part;
            bool blend;
            float scene, away;   // how far its scene is; how far it is (in a scene: along the scene's facing)
        };
        std::vector<Item> items;
        for (const world::Draw &d : draws) {
            float mid[3] = {(d.lo[0] + d.hi[0]) / 2, (d.lo[1] + d.hi[1]) / 2, (d.lo[2] + d.hi[2]) / 2}, w[3];
            math34::Apply(d.world, mid, w);
            const bool faces = d.facing[0] != 0 || d.facing[1] != 0 || d.facing[2] != 0;
            float away = std::hypot(w[0] - eye.at[0], w[1] - eye.at[1], w[2] - eye.at[2]), scene = away;
            if (faces) {
                scene = std::hypot(d.origin[0] - eye.at[0], d.origin[1] - eye.at[1], d.origin[2] - eye.at[2]);
                away = std::fabs((eye.at[0] - w[0]) * d.facing[0] + (eye.at[1] - w[1]) * d.facing[1] + (eye.at[2] - w[2]) * d.facing[2]);
            }
            for (size_t p = 0; p < d.parts.size(); ++p) {
                const world::Material &m = d.mats[p];
                const bool blend = (m.m.flags & FT_MAT_BLEND) || d.opacity < 0.999f;
                items.push_back({&d, p, blend, scene, away});
            }
        }
        std::stable_sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
            if (a.blend != b.blend) return !a.blend;
            if (!a.blend) return false;
            if (a.scene != b.scene) return a.scene > b.scene;
            return a.away > b.away;
        });
        const world::Draw *bound = nullptr;
        for (const Item &it : items) {
            const world::Draw &d = *it.d;
            auto gm = meshes_.find(d.mesh);
            if (gm == meshes_.end()) continue;
            if (bound != &d) {
                float w[16];
                math34::ToGL(d.world, w);
                glUniformMatrix4fv(uWorld_, 1, GL_FALSE, w);
                math34::M inv;
                math34::Inverse(d.world, inv);
                // the normal matrix: the inverse's transpose, column-major
                const float nm[9] = {inv.m[0], inv.m[1], inv.m[2], inv.m[4], inv.m[5], inv.m[6], inv.m[8], inv.m[9], inv.m[10]};
                glUniformMatrix3fv(uNormal_, 1, GL_FALSE, nm);
                float sc[16];
                math34::ToGL(d.sceneInverse, sc);
                glUniformMatrix4fv(uScene_, 1, GL_FALSE, sc);
                glUniform3f(uGlow_, d.hover, d.press, std::max(d.reach, 1e-3f)), glUniform3fv(uSpot_, 1, d.spot);
                glUniform3fv(uSceneLo_, 1, d.clipLo), glUniform3fv(uSceneHi_, 1, d.clipHi);
                glBindBuffer(GL_ARRAY_BUFFER, gm->second.vbo);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gm->second.ibo);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void *>(0));
                glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void *>(12));
                glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 32, reinterpret_cast<void *>(24));
                bound = &d;
            }
            const world::Material &m = d.mats[it.part];
            glUniform4fv(uBase_, 1, m.m.base);
            glUniform3fv(uEmissive_, 1, m.m.emissive);
            glUniform4f(uPbr_, m.m.metallic, m.m.roughness, m.normal ? m.m.normal_scale : 0.f, m.m.cutoff);
            glUniform4f(uLook_, (m.m.flags & FT_MAT_UNLIT) ? 1.f : 0.f, (m.m.flags & FT_MAT_MASK) ? 1.f : 0.f, d.opacity, it.blend ? 1.f : 0.f);
            glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, tex(m.base, white_));
            glActiveTexture(GL_TEXTURE1), glBindTexture(GL_TEXTURE_2D, tex(m.emissive, white_));
            glActiveTexture(GL_TEXTURE2), glBindTexture(GL_TEXTURE_2D, tex(m.normal, flat_));
            glActiveTexture(GL_TEXTURE3), glBindTexture(GL_TEXTURE_2D, tex(m.mr, white_));
            if (m.m.flags & FT_MAT_DOUBLE_SIDED) glDisable(GL_CULL_FACE);
            else glEnable(GL_CULL_FACE);
            if (it.blend) {
                glEnable(GL_BLEND), glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                glDepthMask(GL_FALSE);
            } else {
                glDisable(GL_BLEND), glDepthMask(GL_TRUE);
            }
            const ft_part &p = d.parts[it.part];
            glDrawElements(GL_TRIANGLES, GLsizei(p.count), GL_UNSIGNED_INT, reinterpret_cast<void *>(uintptr_t(p.first) * 4));
        }
    }
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_BLEND), glDisable(GL_CULL_FACE), glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glFrontFace(GL_CCW);
    for (GLuint a = 0; a < 3; ++a) glDisableVertexAttribArray(a);
}

}  // namespace meshgpu
