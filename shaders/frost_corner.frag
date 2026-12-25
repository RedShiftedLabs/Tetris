#version 450

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 FragColor;

layout(std140, set = 3, binding = 0) uniform FrostParams {
    vec4 viewTime; // x=width, y=height, z=time, w=lightBlend
    vec4 style;    // x=intensity, y=warmBounce, z=scale, w=unused
} u;

float hash21(vec2 p) {
    vec3 q = fract(p.xyx * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

// Smooth cubic value noise with zero square grid seams
float smoothNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u2 = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u2.x), mix(c, d, u2.x), u2.y);
}

float fbmSmooth(vec2 p) {
    float v = 0.0;
    float amp = 0.5;
    mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int k = 0; k < 4; ++k) {
        v += amp * smoothNoise(p);
        p = rot * p * 2.04 + vec2(13.7, 9.2);
        amp *= 0.5;
    }
    return v;
}

float bayer4x4(vec2 px) {
    ivec2 c = ivec2(mod(px, 4.0));
    int b0 = (c.x & 1) * 2 + (c.y & 1);
    int b1 = ((c.x >> 1) & 1) * 2 + ((c.y >> 1) & 1);
    int hi = (b0 == 0 ? 0 : (b0 == 1 ? 3 : (b0 == 2 ? 2 : 1)));
    int lo = (b1 == 0 ? 0 : (b1 == 1 ? 3 : (b1 == 2 ? 2 : 1)));
    return float((hi << 2) | lo) / 16.0;
}

void main() {
    float intensity = clamp(u.style.x, 0.0, 1.2);
    if (intensity <= 0.005) {
        discard;
    }

    float w = max(1.0, u.viewTime.x);
    float h = max(1.0, u.viewTime.y);
    float aspect = w / h;

    // Gentle perimeter vignette instead of boxy corner blobs
    vec2 edge = min(v_uv, vec2(1.0) - v_uv);
    float minEdge = min(edge.x * aspect, edge.y);
    float cornerDist = length(vec2(edge.x * aspect, edge.y));
    if (minEdge > 0.065 && cornerDist > 0.19) {
        discard;
    }

    float t = u.viewTime.z;
    float lightBlend = clamp(u.viewTime.w, 0.0, 1.0);

    // Organic curved ice filaments + subtle ordered-dither pixel ice bands
    vec2 flowP = vec2(v_uv.x * aspect, v_uv.y) * 9.5;
    float n1 = fbmSmooth(flowP);
    float n2 = fbmSmooth(flowP * 2.3 + vec2(n1 * 1.4, -n1 * 1.2));
    float wisp = pow(clamp(1.0 - abs(n2 * 2.0 - 1.0), 0.0, 1.0), 3.0);

    float rimBand = exp(-minEdge * 62.0);
    float cornerGlow = exp(-cornerDist * 19.0) * (0.45 + 0.55 * n1);
    float crystalFiligree = wisp * (0.55 * exp(-cornerDist * 12.0) + 0.45 * exp(-minEdge * 38.0));

    float rawA = (rimBand * 0.22 + cornerGlow * 0.18 + crystalFiligree * 0.26) * intensity;
    float dither = (bayer4x4(floor(gl_FragCoord.xy * 0.5)) - 0.5) * 0.04;
    float a = clamp(rawA + dither, 0.0, 0.34);
    if (a <= 0.004) {
        discard;
    }

    float sparkle = sin(t * 1.1 + flowP.x * 2.2 + flowP.y * 1.9 + n1 * 4.0) * 0.5 + 0.5;
    vec3 iceCyan = mix(vec3(0.56, 0.84, 1.00), vec3(0.95, 0.99, 1.00),
                       clamp(crystalFiligree * 1.2 + sparkle * 0.25, 0.0, 1.0));
    vec3 lightFrost = mix(vec3(0.52, 0.72, 0.94), vec3(0.98, 0.99, 1.00), 0.65);
    vec3 col = mix(iceCyan, lightFrost, lightBlend);

    // Soft warm glow right along lower edge when dark hearth lights are warm
    float bottomGlow = (1.0 - smoothstep(0.0, 0.18, v_uv.y)) * (1.0 - lightBlend) * u.style.y;
    col = mix(col, vec3(1.00, 0.84, 0.56), bottomGlow * 0.16);

    FragColor = vec4(col, a);
}
