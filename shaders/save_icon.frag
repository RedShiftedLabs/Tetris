#version 450

layout(location = 0) in vec2 v_uv;

layout(location = 0) out vec4 FragColor;

layout(std140, set = 3, binding = 0) uniform SaveIconParams {
    vec4 primary;   // rgb = bottom-left neon accent (e.g. Lime)
    vec4 secondary; // rgb = top-right fold accent (e.g. Blue/Pink)
    vec4 flags;     // x = smallMode (0.0 or 1.0)
} u;

float sdRoundBox(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

void main() {
    float small = step(0.5, u.flags.x);
    vec2 p = v_uv - vec2(0.5, 0.51);

    // Document silhouette with rounded corners and top-right dog-ear cut.
    vec2 docHalf = vec2(0.355, 0.425);
    float docRadius = mix(0.056, 0.072, small);
    float foldSum = 0.560; // plane: p.x + p.y <= foldSum

    float dBox = sdRoundBox(p, docHalf, docRadius);
    float dCutPlane = (p.x + p.y - foldSum) * 0.70710678;
    float dDoc = max(dBox, dCutPlane);

    // Folded corner flap bounded cleanly inside the document box edges.
    vec2 flapMin = vec2(docHalf.x - (docHalf.x + docHalf.y - foldSum),
                        docHalf.y - (docHalf.x + docHalf.y - foldSum));
    float flapRadius = 0.028;
    float dFlapCorner =
        length(max((flapMin + flapRadius) - p, 0.0)) - flapRadius;
    float dFlap = max(max(dFlapCorner, dCutPlane), dBox);

    // Crisp drop shadow underneath the document without muddy outer bleed.
    vec2 pShadow = p - vec2(0.0, -0.022);
    float dShadowDoc =
        max(sdRoundBox(pShadow, docHalf, docRadius),
            (pShadow.x + pShadow.y - foldSum) * 0.70710678);
    float outerShadow = exp(-max(dShadowDoc, 0.0) * 64.0) * 0.42 *
                        smoothstep(0.085, 0.0, max(dShadowDoc, 0.0));

    vec3 glowTint = mix(u.primary.rgb, u.secondary.rgb,
                        clamp(v_uv.x * 0.65 + v_uv.y * 0.35, 0.0, 1.0));

    // Document interior base shading.
    vec3 bg = mix(vec3(0.042, 0.038, 0.108), vec3(0.115, 0.098, 0.228),
                  clamp(v_uv.y * 0.75 + v_uv.x * 0.25, 0.0, 1.0));
    bg += u.primary.rgb * (0.14 * exp(-dot(p - vec2(-0.18, -0.22),
                                           p - vec2(-0.18, -0.22)) * 4.5));
    bg += u.secondary.rgb * (0.18 * exp(-dot(p - vec2(0.14, 0.22),
                                             p - vec2(0.14, 0.22)) * 4.0));

    // Embossed sunken matrix window + grid lines (hidden at <=48px for clarity).
    vec2 gridHalf = vec2(0.260, 0.245);
    float dWindow = sdRoundBox(p - vec2(0.0, -0.035), gridHalf, 0.032);
    float inWindow = 1.0 - smoothstep(-0.004, 0.004, dWindow);
    bg = mix(bg, bg * 0.58, inWindow * 0.75);

    vec2 cellUv = fract((p - vec2(0.0, -0.035)) * 12.0) - 0.5;
    float gridLine = 1.0 - smoothstep(0.41, 0.47, max(abs(cellUv.x), abs(cellUv.y)));
    float gridMask = inWindow * (1.0 - gridLine) * (1.0 - small);
    bg += mix(u.secondary.rgb, vec3(0.26, 0.24, 0.44), 0.55) * gridMask * 0.24;

    // Subtle window border.
    float winStroke = 1.0 - smoothstep(0.0, 0.006, abs(dWindow));
    bg += mix(u.primary.rgb, u.secondary.rgb, 0.5) * winStroke * 0.35;

    // Diagonal glass specular sheen across page body.
    float sheen = exp(-pow((p.x * 0.8 + p.y * 0.55 - 0.05) * 6.5, 2.0));
    bg += vec3(0.85, 0.90, 1.0) * sheen * 0.065;

    // Top-left header accent bars (classic save cartridge / file label).
    float dBarA = sdRoundBox(p - vec2(-0.185, 0.315), vec2(0.075, 0.016), 0.010);
    float dBarB = sdRoundBox(p - vec2(-0.205, 0.265), vec2(0.055, 0.012), 0.008);
    float barAMask = 1.0 - smoothstep(-0.003, 0.003, dBarA);
    float barBMask = 1.0 - smoothstep(-0.003, 0.003, dBarB);
    bg = mix(bg, u.primary.rgb * 1.15, barAMask * 0.92);
    bg = mix(bg, u.secondary.rgb * 1.05, barBMask * 0.82);

    // Neon bevel border around the outer document edge.
    float borderThickness = mix(0.015, 0.024, small);
    float borderMask = 1.0 - smoothstep(borderThickness * 0.45, borderThickness, -dDoc);
    bg = mix(bg, mix(glowTint, vec3(0.98), 0.22), borderMask * 0.88);

    // Soft cast shadow from the folded flap onto the document body.
    vec2 flapShadowOff = p - vec2(-0.022, -0.026);
    float dFlapShadow =
        max(length(max((flapMin + flapRadius) - flapShadowOff, 0.0)) - flapRadius,
            (flapShadowOff.x + flapShadowOff.y - foldSum) * 0.70710678);
    float creaseShadow = 1.0 - smoothstep(-0.010, 0.045, dFlapShadow);
    bg *= mix(1.0, 0.42, creaseShadow);

    // Folded corner flap surface & rim.
    float flapAlpha = 1.0 - smoothstep(-0.004, 0.004, dFlap);
    vec3 flapColor = mix(vec3(0.18, 0.17, 0.34),
                         mix(u.secondary.rgb, vec3(0.96, 0.96, 1.0), 0.38),
                         clamp((p.x + p.y - 0.34) * 3.8, 0.0, 1.0));
    float flapRim = 1.0 - smoothstep(0.006, 0.013, -dFlap);
    flapColor = mix(flapColor, vec3(0.98, 0.97, 1.0), flapRim * 0.55);

    // Composite crisp document over subtle drop shadow.
    vec3 docColor = mix(bg, flapColor, flapAlpha);
    float docAlpha = 1.0 - smoothstep(-0.004, 0.004, dDoc);

    vec3 extColor = vec3(0.015, 0.012, 0.035);
    float extAlpha = clamp(outerShadow, 0.0, 1.0);

    vec3 outRgb = mix(extColor, docColor, docAlpha);
    float outAlpha = clamp(docAlpha + extAlpha * (1.0 - docAlpha), 0.0, 1.0);

    FragColor = vec4(outRgb, outAlpha);
}
