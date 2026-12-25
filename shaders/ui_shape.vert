#version 450

layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aRect;
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec4 aBorderColor;
layout(location = 4) in vec4 aParams;

layout(location = 0) out vec2 v_localPos;
layout(location = 1) out vec2 v_uv;
layout(location = 2) out float v_topFrac;
layout(location = 3) out vec4 v_color;
layout(location = 4) out vec4 v_borderColor;
layout(location = 5) out vec2 v_size;
layout(location = 6) out vec4 v_params;

layout(std140, set = 1, binding = 0) uniform UiShapeParams {
    mat4 uProjection;
} u;

void main() {
    vec2 worldPos = aRect.xy + aPos * aRect.zw;
    gl_Position = u.uProjection * vec4(worldPos, 0.0, 1.0);
    v_localPos = aPos;
    v_uv = aPos + 0.5;
    v_topFrac = (u.uProjection[1][1] < 0.0) ? (0.5 - aPos.y) : (aPos.y + 0.5);
    v_color = aColor;
    v_borderColor = aBorderColor;
    v_size = aRect.zw;
    v_params = aParams;
}
