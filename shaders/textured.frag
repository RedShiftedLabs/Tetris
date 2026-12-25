#version 450

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in float v_layer;

layout(location = 0) out vec4 FragColor;

layout(set = 2, binding = 0) uniform sampler2DArray uBlockArray;

void main() {
    FragColor = texture(uBlockArray, vec3(v_uv, v_layer)) * v_color;
}
