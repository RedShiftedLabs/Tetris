#version 450

layout(location = 0) in vec2 aQuadPos;      // [-0.5, +0.5]
layout(location = 1) in vec4 aCenterSize;   // x, y, radiusPx, rotationRad
layout(location = 2) in vec4 aColor;        // rgba
layout(location = 3) in vec4 aSeedParams;   // arms(6), branches(2..4), crystalType(0..2), glint(0..1)

layout(location = 0) out vec2 v_local;
layout(location = 1) out vec4 v_color;
layout(location = 2) out vec4 v_seed;

layout(std140, set = 1, binding = 0) uniform SnowParams {
    mat4 uViewProj;
} u;

void main() {
    float c = cos(aCenterSize.w);
    float s = sin(aCenterSize.w);
    vec2 scaled = aQuadPos * (aCenterSize.z * 2.4);
    vec2 rotated = vec2(scaled.x * c - scaled.y * s,
                        scaled.x * s + scaled.y * c);
    gl_Position = u.uViewProj * vec4(aCenterSize.xy + rotated, 0.0, 1.0);
    v_local = aQuadPos * 2.4;
    v_color = aColor;
    v_seed = aSeedParams;
}
