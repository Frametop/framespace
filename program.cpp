// ft-space's shaders (program.h).
#include "program.h"

#include <cstdio>
#include <string>

namespace program {

namespace {

// What each kind leaves out or takes in: LIT, CUT, MAPS (program.h).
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
varying vec2 vUv;
void main() {
    vec4 p = uWorld * vec4(aPos, 1.0);
    vPos = p.xyz;
#ifdef CUT
    vScene = (uScene * p).xyz;
#endif
#ifdef LIT
    vNrm = uNormal * aNrm;
#endif
    vUv = aUv;
    gl_Position = uClip * p;
}
)";

// uPbr: metallic, roughness, normal scale, cut-off. uLook.yzw: cut out, opacity, see-through. uGlow: hover, press,
// the light's reach; uSpot its middle (world::Draw).
const char *kFragment = R"(
#ifdef MAPS
#extension GL_OES_standard_derivatives : enable
#endif
precision highp float;
varying vec3 vPos;
varying vec2 vUv;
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
uniform sampler2D tBase;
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
    vec4 bt = texture2D(tBase, vUv);
    vec4 base = uBase * vec4(lin(bt.rgb), bt.a);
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
    vec3 n = normalize(vNrm);
    vec3 v = normalize(uEye - vPos);
    if (!gl_FrontFacing) n = -n;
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
    vec3 colour = ambient * diffuse + env * fa + (diffuse + spec * PI) * nl * 1.6 + emissive;
#endif
    // pointed at: brighter round the pointer, more so pressed, with a rim on what's lit. What's
    // clear is made less so, or a faint button's face couldn't show it.
    if (uGlow.x + uGlow.y > 0.0) {
        vec3 from = (vPos - uSpot) / uGlow.z;
        float spot = exp(-dot(from, from));
#ifdef LIT
        float rim = pow(1.0 - max(dot(normalize(vNrm), normalize(uEye - vPos)), 0.0), 2.0);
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

// A hand's shape: depth and no colour, uNearer metres nearer the eye than it is.
const char *kHandVertex = R"(
precision highp float;
attribute vec3 aPos;
uniform mat4 uClip;
uniform vec3 uEye;
uniform float uNearer;
void main() { gl_Position = uClip * vec4(aPos + normalize(uEye - aPos) * uNearer, 1.0); }
)";
const char *kHandFragment = R"(
precision mediump float;
void main() { gl_FragColor = vec4(0.0); }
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

// A program of the two, its attributes aPos, aNrm, aUv. 0 with a line on stderr.
GLuint Link(const std::string &vertex, const std::string &fragment, const char *who) {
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

}  // namespace

bool Program::Make(int kind, const char *who) {
    std::string has;
    if (kind & kLit) has += "#define LIT\n";
    if (kind & kCut) has += "#define CUT\n";
    if (kind & kMaps) has += "#define MAPS\n";
    id = Link(has + kVertex, has + kFragment, who);
    if (!id) return false;
    auto at = [&](const char *name) { return glGetUniformLocation(id, name); };
    uWorld = at("uWorld"), uNormal = at("uNormal"), uClip = at("uClip"), uEye = at("uEye"), uLight = at("uLight");
    uBase = at("uBase"), uEmissive = at("uEmissive"), uPbr = at("uPbr"), uLook = at("uLook"), uGlow = at("uGlow"), uSpot = at("uSpot");
    uScene = at("uScene"), uSceneLo = at("uSceneLo"), uSceneHi = at("uSceneHi");
    glUseProgram(id);
    glUniform1i(at("tBase"), 0), glUniform1i(at("tEmissive"), 1), glUniform1i(at("tNormal"), 2), glUniform1i(at("tMr"), 3);
    return true;
}

void Program::Done() {
    if (id) glDeleteProgram(id);
    *this = Program();
}

GLuint Hand(const char *who) { return Link(kHandVertex, kHandFragment, who); }

}  // namespace program
