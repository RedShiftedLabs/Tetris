#version 450

layout(location = 0) in vec2 aPos;

layout(location = 0) out vec2 v_uv;

void main() {
    gl_Position = vec4(aPos, 0.0, 1.0);
    v_uv = aPos * 0.5 + 0.5;
}
