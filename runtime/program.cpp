// framespace's shaders (program.h).
#include "program.h"

#include <cstdio>
#include <string>

namespace program {

namespace {

// What each kind leaves out or takes in: LIT, CUT, MAPS, TEX (program.h).
const char *kVertex = R"(
precision highp float;
attribute vec3 aPos;
attribute vec3 aNrm;
attribute vec2 aUv;
uniform mat4 uWorld;
uniform mat4 uClip;
#ifdef CUT
uniform mat4 uScene;
varying vec3 vScene;
#endif
varying vec3 vPos;
#ifdef LIT
uniform mat3 uNormal;
varying vec3 vNrm;
#endif
#if defined(TEX) || defined(MAPS)
varying vec2 vUv;
#endif
void main() {
    vec4 p = uWorld * vec4(aPos, 1.0);
    vPos = p.xyz;
#ifdef CUT
    vScene = (uScene * p).xyz;
#endif
#ifdef LIT
    vNrm = uNormal * aNrm;
#endif
#if defined(TEX) || defined(MAPS)
    vUv = aUv;
#endif
    gl_Position = uClip * p;
}
)";

// uPbr: metallic, roughness, normal scale, cut-off. uLook: text mip bias, cut out, opacity, see-through. uGlow: hover, press,
// the light's reach; uSpot its middle (world::Draw).
const char *kFragment = R"(
#ifdef MAPS
#extension GL_OES_standard_derivatives : enable
#endif
precision highp float;
varying vec3 vPos;
#if defined(TEX) || defined(MAPS)
varying vec2 vUv;
#endif
#ifdef LIT
varying vec3 vNrm;
uniform vec3 uEye;
uniform vec3 uLight;
#endif
#ifdef CUT
varying vec3 vScene;
uniform vec3 uSceneLo;
uniform vec3 uSceneHi;
#endif
uniform vec4 uBase;
uniform vec3 uEmissive;
uniform vec4 uPbr;
uniform vec4 uLook;
uniform vec3 uGlow;
uniform vec3 uSpot;
#ifdef TEX
uniform sampler2D tBase;
#endif
#ifdef MAPS
uniform sampler2D tEmissive;
uniform sampler2D tNormal;
uniform sampler2D tMr;
#endif
const float PI = 3.14159265;
vec3 lin(vec3 c) { return pow(c, vec3(2.2)); }
void main() {
#ifdef CUT
    // only what's inside its scene's bounds (world::Bounds)
    if (any(lessThan(vScene, uSceneLo)) || any(greaterThan(vScene, uSceneHi))) discard;
#endif
#ifdef TEX
#ifdef LIT
    vec4 bt = texture2D(tBase, vUv);
#else
    vec4 bt = texture2D(tBase, vUv, uLook.x);
#endif
    vec4 base = uBase * vec4(lin(bt.rgb), bt.a);
#else
    vec4 base = uBase;
#endif
    float alpha = uLook.w > 0.5 ? base.a * uLook.z : 1.0;   // what's solid is solid, whatever its picture's alpha
#ifdef CUT
    if (uLook.y > 0.5 && base.a < uPbr.w) discard;
#endif
    vec3 emissive = uEmissive;
#ifdef MAPS
    emissive *= lin(texture2D(tEmissive, vUv).rgb);
#endif
#ifndef LIT
    vec3 colour = base.rgb + emissive;
#else
    vec3 nRaw = normalize(vNrm);
    vec3 n = gl_FrontFacing ? nRaw : -nRaw;
    vec3 v = normalize(uEye - vPos);
    float metal = uPbr.x, rough = uPbr.y;
#ifdef MAPS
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
    metal *= mr.b, rough *= mr.g;
#endif
    metal = clamp(metal, 0.0, 1.0), rough = clamp(rough, 0.04, 1.0);
    vec3 l = uLight;
    vec3 h = normalize(l + v);
    float nl = max(dot(n, l), 0.0), nv = max(dot(n, v), 1e-3), nh = max(dot(n, h), 0.0), vh = max(dot(v, h), 0.0);
    vec3 f0 = mix(vec3(0.04), base.rgb, metal);
    float a = rough * rough, a2 = a * a;
    float denom = nh * nh * (a2 - 1.0) + 1.0;
    float d = a2 / (PI * denom * denom);
    float k = (rough + 1.0) * (rough + 1.0) * 0.125;
    float g = nv / (nv * (1.0 - k) + k) * nl / (nl * (1.0 - k) + k);
    float ivh = 1.0 - vh, ivh2 = ivh * ivh;
    vec3 f = f0 + (1.0 - f0) * (ivh2 * ivh2 * ivh);
    vec3 spec = d * g * f / (4.0 * nl * nv + 1e-4);
    vec3 diffuse = base.rgb * (1.0 - metal);
    // the room's light from above, a little warmer from below
    vec3 sky = vec3(0.62, 0.66, 0.72), ground = vec3(0.30, 0.27, 0.24);
    vec3 ambient = mix(ground, sky, n.y * 0.5 + 0.5);
    vec3 r = reflect(-v, n);
    vec3 env = mix(ground, sky, r.y * 0.5 + 0.5) * mix(1.0, 0.35, rough);
    float inv = 1.0 - nv, inv2 = inv * inv;
    vec3 fa = f0 + (max(vec3(1.0 - rough), f0) - f0) * (inv2 * inv2 * inv);
    vec3 colour = ambient * diffuse + env * fa + (diffuse + spec * PI) * nl * 1.6 + emissive;
#endif
    // pointed at: brighter round the pointer, more so pressed, with a rim on what's lit. What's
    // clear is made less so, or a faint button's face couldn't show it.
    if (uGlow.x + uGlow.y > 0.0) {
        vec3 from = (vPos - uSpot) / uGlow.z;
        float spot = exp(-dot(from, from));
#ifdef LIT
        float rim1 = 1.0 - max(dot(nRaw, v), 0.0);
        float rim = rim1 * rim1;
#else
        float rim = 0.0;
#endif
        float glow = uGlow.x * (0.07 + 0.30 * spot + 0.12 * rim) + uGlow.y * (0.06 + 0.14 * spot);
        colour = colour * (1.0 + 1.2 * glow) + vec3(glow);
        alpha += (1.0 - alpha) * glow * min(alpha * 24.0, 1.0);
    }
    colour = colour / (colour + vec3(0.9)) * 1.9;   // a soft shoulder: no hard clipping on highlights
    gl_FragColor = vec4(pow(clamp(colour, 0.0, 1.0), vec3(1.0 / 2.2)), alpha);
}
)";

GLuint Compile(GLenum kind, const std::string &text, const char *who) {
    GLuint s = glCreateShader(kind);
    const char *src = text.c_str();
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

}  // namespace

// A program of the two, its attributes aPos, aNrm, aUv. 0 with a line on stderr.
GLuint Link(const std::string &vertex, const std::string &fragment, const char *who) {
    const GLuint vs = Compile(GL_VERTEX_SHADER, vertex, who), fs = Compile(GL_FRAGMENT_SHADER, fragment, who);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    const GLuint prog = glCreateProgram();
    glAttachShader(prog, vs), glAttachShader(prog, fs);
    glBindAttribLocation(prog, 0, "aPos"), glBindAttribLocation(prog, 1, "aNrm"), glBindAttribLocation(prog, 2, "aUv");
    glLinkProgram(prog);
    glDeleteShader(vs), glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) return std::fprintf(stderr, "%s: the shader doesn't link\n", who), glDeleteProgram(prog), 0;
    return prog;
}

const char *kFlatVertex = R"(
precision highp float;
attribute vec3 aPos;
uniform mat4 uWorld;
uniform mat4 uClip;
void main() {
    gl_Position = uClip * (uWorld * vec4(aPos, 1.0));
}
)";

const char *kFlatFragment = R"(
precision mediump float;
uniform vec4 uBase;
void main() {
    gl_FragColor = uBase;
}
)";

bool Program::Make(int kind, const char *who) {
    if (kind == kFlat) {
        id = Link(kFlatVertex, kFlatFragment, who);
        if (!id) return false;
        auto at = [&](const char *name) { return glGetUniformLocation(id, name); };
        uWorld = at("uWorld"), uClip = at("uClip"), uBase = at("uBase");
        return true;
    }
    std::string has;
    if (kind & kLit) has += "#define LIT\n";
    if (kind & kCut) has += "#define CUT\n";
    if (kind & kMaps) has += "#define MAPS\n";
    if (kind & kTex) has += "#define TEX\n";
    id = Link(has + kVertex, has + kFragment, who);
    if (!id) return false;
    auto at = [&](const char *name) { return glGetUniformLocation(id, name); };
    uWorld = at("uWorld"), uNormal = at("uNormal"), uClip = at("uClip"), uEye = at("uEye"), uLight = at("uLight");
    uBase = at("uBase"), uEmissive = at("uEmissive"), uPbr = at("uPbr"), uLook = at("uLook"), uGlow = at("uGlow"), uSpot = at("uSpot");
    uScene = at("uScene"), uSceneLo = at("uSceneLo"), uSceneHi = at("uSceneHi");
    glUseProgram(id);
    if (kind & kTex) glUniform1i(at("tBase"), 0);
    if (kind & kMaps) glUniform1i(at("tEmissive"), 1), glUniform1i(at("tNormal"), 2), glUniform1i(at("tMr"), 3);
    return true;
}

void Program::Done() {
    if (id) glDeleteProgram(id);
    *this = Program();
}

}  // namespace program
