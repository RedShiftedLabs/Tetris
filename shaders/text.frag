#version 450

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in float v_layer;

layout(location = 0) out vec4 FragColor;

layout(set = 2, binding = 0) uniform sampler2D uTextAtlas;

void main() {
    // Average four subpixels at -1 mip bias for crisp small labels across DPI scales.
    vec2 dx = dFdx(v_uv) * 0.25;
    vec2 dy = dFdy(v_uv) * 0.25;
    float coverage = texture(uTextAtlas, v_uv - dx - dy, -1.0).r
                   + texture(uTextAtlas, v_uv + dx - dy, -1.0).r
                   + texture(uTextAtlas, v_uv - dx + dy, -1.0).r
                   + texture(uTextAtlas, v_uv + dx + dy, -1.0).r;
    FragColor = vec4(v_color.rgb, v_color.a * coverage * 0.25);
}
