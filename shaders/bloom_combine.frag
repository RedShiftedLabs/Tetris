#version 450

layout(location = 0) in vec2 TexCoords;

layout(location = 0) out vec4 FragColor;

layout(set = 2, binding = 0) uniform sampler2D sceneTexture;
layout(set = 2, binding = 1) uniform sampler2D bloomTexture;
layout(set = 2, binding = 2) uniform sampler2D wideBloomTexture;

layout(std140, set = 3, binding = 0) uniform CombineParams {
    vec4 params; // x = bloomIntensity, y = impactPunch
} u;

void main() {
    float bloomIntensity = u.params.x;
    float impactPunch = u.params.y;

    vec2 centered = TexCoords - 0.5;
    vec3 scene = texture(sceneTexture, TexCoords).rgb;
    if (impactPunch > 0.001) {
        vec2 split = centered * (impactPunch * 0.0065);
        scene.r = mix(scene.r, texture(sceneTexture, TexCoords + split).r, 0.72);
        scene.b = mix(scene.b, texture(sceneTexture, TexCoords - split).b, 0.72);
        scene *= 1.0 + impactPunch * 0.08;
    }

    vec3 tightBloom = texture(bloomTexture, TexCoords).rgb;
    vec3 wideBloom = texture(wideBloomTexture, TexCoords).rgb;
    vec3 bloom = tightBloom * 0.65 + wideBloom * 0.55;

    vec3 color = scene + bloom * bloomIntensity;

    vec3 over = max(vec3(0.0), color - 0.85);
    color = color - over + over / (1.0 + over * 0.45);

    float dist2 = dot(centered, centered);
    float vignette = 1.0 - smoothstep(0.18, 0.72, dist2) * 0.22;
    color *= vignette;

    FragColor = vec4(color, 1.0);
}
