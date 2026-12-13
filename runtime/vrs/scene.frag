#version 460
layout(location=0) in vec4 base;
layout(location=1) in vec3 n;
layout(location=2) in vec2 coord;
layout(location=0) out vec4 color;
void main() {
    // Negative alpha selects the synthetic single-pixel calibration bars.
    if (base.a < 0) {
        color = vec4(mod(floor(gl_FragCoord.x),2.),base.g,0,1);
        return;
    }
    if (base.b < 0) { color = vec4(base.rg,0,base.a); return; }
    vec3 light = normalize(vec3(1,2,3));
    float diffuse = max(0.,dot(normalize(n + vec3(.0001)),light));
    vec3 rgb = base.rgb*(.25 + .75*diffuse) + .15*pow(diffuse,16.) + .05*fract(coord.x*8.);
    color = vec4(rgb*base.a,base.a);
}
