#version 460
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(push_constant) uniform Item { mat4 matrix; vec4 color; } item;
layout(location=0) out vec4 base;
layout(location=1) out vec3 n;
layout(location=2) out vec2 coord;
void main() {
    gl_Position = item.matrix * vec4(position,1);
    gl_Position.z = (gl_Position.z + gl_Position.w) * .5;
    base = item.color;
    n = normal;
    coord = uv;
}
