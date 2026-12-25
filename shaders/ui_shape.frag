#version 450

layout(location = 0) in vec2 v_localPos;
layout(location = 1) in vec2 v_uv;
layout(location = 2) in float v_topFrac;
layout(location = 3) in vec4 v_color;
layout(location = 4) in vec4 v_borderColor;
layout(location = 5) in vec2 v_size;
layout(location = 6) in vec4 v_params;

layout(location = 0) out vec4 FragColor;

float sdRoundedBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

void main() {
    float cornerRadius = v_params.x;
    float borderWidth = v_params.y;
    float sheen = v_params.z;
    float sheenPhase = v_params.w;

    vec2 p = v_localPos * v_size;
    vec2 halfSize = v_size * 0.5;
    float distance = sdRoundedBox(p, halfSize, cornerRadius);
    float smoothness = 0.70;
    float alpha = 1.0 - smoothstep(-smoothness, smoothness, distance);
    float borderDistance = distance + borderWidth;
    float borderAlpha = 1.0 - smoothstep(-smoothness, smoothness, borderDistance);

    vec4 baseFill = v_color;
    vec4 baseBorder = v_borderColor;
    if (borderWidth > 0.0) {
        float gradT = smoothstep(0.0, 1.0, v_topFrac);
        baseFill.rgb = mix(baseFill.rgb * 0.88,
                           mix(baseFill.rgb, vec3(0.98, 0.97, 1.0), 0.06),
                           gradT);
        baseBorder.rgb = mix(baseBorder.rgb, vec3(1.0), 0.16 * gradT * gradT);
    }

    vec4 finalColor = mix(baseBorder, baseFill, borderAlpha);

    if (borderWidth > 0.0) {
        float innerMask = borderAlpha *
                          smoothstep(-borderWidth - 2.4, -borderWidth - 0.35, distance);
        float topMask = smoothstep(0.58, 0.98, v_topFrac);
        finalColor.rgb = mix(finalColor.rgb, vec3(1.0), 0.18 * innerMask * topMask);

        if (sheen > 0.001) {
            vec2 d = v_uv - 0.5;
            float radialGlow = exp(-dot(d, d) * 4.5);
            finalColor.rgb = mix(finalColor.rgb, vec3(1.0),
                                 0.08 * sheen * radialGlow * borderAlpha);
            float sweepPos = mix(-0.35, 1.35, clamp(sheenPhase, 0.0, 1.0));
            float diag = v_uv.x * 0.80 + (1.0 - v_topFrac) * 0.20;
            float band = exp(-pow((diag - sweepPos) * 7.5, 2.0));
            finalColor.rgb += vec3(1.0) * (0.14 * sheen * band * borderAlpha);
        }
    }

    FragColor = vec4(finalColor.rgb, finalColor.a * alpha);
}
