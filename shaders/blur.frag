#version 450

layout(location = 0) in vec2 TexCoords;

layout(location = 0) out vec4 FragColor;

layout(set = 2, binding = 0) uniform sampler2D image;

layout(std140, set = 3, binding = 0) uniform BlurParams {
    vec4 texelDir; // xy = texelStep * axisDirection
} u;

void main() {
    // 5-fetch hardware-linear Gaussian filter matching a 9-tap separable kernel.
    vec2 step1 = u.texelDir.xy * 1.3846154;
    vec2 step2 = u.texelDir.xy * 3.2307692;
    vec3 result = texture(image, TexCoords).rgb * 0.2270270
                + (texture(image, TexCoords + step1).rgb
                 + texture(image, TexCoords - step1).rgb) * 0.3162162
                + (texture(image, TexCoords + step2).rgb
                 + texture(image, TexCoords - step2).rgb) * 0.0702703;
    FragColor = vec4(result, 1.0);
}
