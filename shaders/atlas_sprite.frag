#version 450

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 2) in float v_mode;
layout(location = 3) in vec2 v_worldPos;

layout(location = 0) out vec4 FragColor;

layout(set = 2, binding = 0) uniform sampler2DArray uWinterAtlas;

layout(std140, set = 3, binding = 0) uniform AtlasEnvParams {
    vec4 env; // x=atlasW, y=atlasH, z=timeSec, w=lightBlend
} u;

float bayer4x4(vec2 texel) {
    ivec2 c = ivec2(mod(texel, 4.0));
    int b0 = (c.x & 1) * 2 + (c.y & 1);
    int b1 = ((c.x >> 1) & 1) * 2 + ((c.y >> 1) & 1);
    int hi = (b0 == 0 ? 0 : (b0 == 1 ? 3 : (b0 == 2 ? 2 : 1)));
    int lo = (b1 == 0 ? 0 : (b1 == 1 ? 3 : (b1 == 2 ? 2 : 1)));
    return float((hi << 2) | lo) / 16.0;
}

void main() {
    vec4 tex = texture(uWinterAtlas, vec3(v_uv, 0.0));
    if (tex.a < 0.1) {
        discard;
    }

    // Silhouette shadow pass for pixel-exact contact shadows
    if (v_mode < -0.5) {
        FragColor = vec4(v_color.rgb, tex.a * v_color.a);
        return;
    }

    vec4 attr = texture(uWinterAtlas, vec3(v_uv, 1.0));
    vec2 atlasSz = max(u.env.xy, vec2(1.0));
    vec2 texel = floor(v_uv * atlasSz);
    float timeSec = u.env.z;
    float lightBlend = clamp(u.env.w, 0.0, 1.0);
    float dither = bayer4x4(texel) - 0.5;

    // Theme-aware pixel-aligned cel + ordered-dither shading
    vec3 shadowTint = mix(vec3(0.10, 0.14, 0.34), vec3(0.38, 0.52, 0.80), lightBlend);
    vec3 rimTint = mix(vec3(1.00, 0.94, 0.82), vec3(1.00, 1.00, 1.00), lightBlend);
    float shadeVal = attr.b;
    float toneVal = attr.g;
    float litStep = step(0.42, shadeVal + dither * 0.14);
    float rimStep = step(0.78, toneVal + dither * 0.10);

    vec3 rgb = tex.rgb;
    if (attr.a > 0.1) {
        rgb = mix(mix(rgb, shadowTint, 0.17), rgb, litStep);
        rgb = mix(rgb, rimTint, rimStep * 0.11 * (1.0 - attr.r));

        // Gentle frost/specular glint sweep across high-tone glass, chrome & snow pixels
        float glintWave = sin(timeSec * 1.45 - v_worldPos.x * 0.012 + v_worldPos.y * 0.016);
        float glint = smoothstep(0.90, 0.99, glintWave) * step(0.84, toneVal) * (1.0 - attr.r);
        rgb += mix(vec3(0.18, 0.24, 0.32), vec3(0.12, 0.16, 0.22), lightBlend) * glint;
    }

    // Warm spatial-phased HDR emissive glow for fairy bulbs, stars, beacons & headlights
    if (attr.r > 0.05) {
        float worldPhase = v_worldPos.x * 0.031 + v_worldPos.y * 0.023;
        float texPhase = texel.x * 0.79 + texel.y * 0.57;
        float twinkle = 0.82 + 0.18 * sin(timeSec * 4.0 + worldPhase + texPhase);
        float hdrLift = 1.28 + clamp(v_mode, 0.0, 2.5) * 0.42;
        vec3 emissive = tex.rgb * (hdrLift * twinkle);
        rgb = mix(rgb, emissive, clamp(attr.r, 0.0, 1.0));
    }

    FragColor = vec4(rgb * v_color.rgb, tex.a * v_color.a);
}
