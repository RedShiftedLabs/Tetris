#version 450

layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;
layout(location = 3) in float aLayer;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;
layout(location = 2) out float v_mode;
layout(location = 3) out vec2 v_worldPos;

layout(std140, set = 1, binding = 0) uniform AtlasParams {
    mat4 uViewProj;
    vec4 uTint;
} u;

void main() {
    gl_Position = u.uViewProj * vec4(aPos, 0.0, 1.0);
    v_uv = aUv;
    v_color = aColor * u.uTint;
    v_mode = aLayer;
    v_worldPos = aPos;
}
