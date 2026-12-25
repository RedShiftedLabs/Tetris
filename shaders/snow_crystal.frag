#version 450

layout(location = 0) in vec2 v_local; // normalized radius units [-1.2, +1.2]
layout(location = 1) in vec4 v_color;
layout(location = 2) in vec4 v_seed;  // x=arms/complexity, y=branchCount, z=type(0=dendrite,1=plate,2=softBokeh), w=goldShimmer

layout(location = 0) out vec4 FragColor;

float sdSegment(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a;
    vec2 ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-5), 0.0, 1.0);
    return length(pa - ba * h);
}

void main() {
    float r = length(v_local);
    if (r > 1.15) {
        discard;
    }

    float cType = v_seed.z;
    if (cType > 1.5) {
        // Soft foreground bokeh / snow puff
        float soft = exp(-r * r * 3.4) * (1.0 - smoothstep(0.65, 1.10, r));
        FragColor = vec4(v_color.rgb, v_color.a * soft);
        return;
    }

    // 6-fold crystallographic rotational fold
    float angle = atan(v_local.y, v_local.x);
    const float kSector = 1.0471975512; // pi / 3
    float folded = abs(mod(angle + kSector * 0.5, kSector) - kSector * 0.5);
    vec2 p = vec2(cos(folded), sin(folded)) * r;

    float d = sdSegment(p, vec2(0.0), vec2(0.92, 0.0));
    float strokeW = mix(0.045, 0.028, clamp(v_seed.y * 0.25, 0.0, 1.0));

    if (cType < 0.5) {
        // Stellar dendrite with angled side branches
        int branches = int(clamp(v_seed.y, 1.0, 4.0));
        for (int i = 1; i <= 4; ++i) {
            if (i > branches) break;
            float t = 0.24 + float(i) * 0.165;
            float len = 0.34 * (1.08 - t * 0.72);
            vec2 root = vec2(t, 0.0);
            vec2 tip = root + vec2(len * 0.52, len * 0.854);
            d = min(d, sdSegment(p, root, tip));
        }
        // Core hexagonal prism
        float hexR = max(p.x, p.x * 0.5 + p.y * 0.8660254);
        d = min(d, hexR - 0.17);
    } else {
        // Hexagonal plate + notched tips
        float hexOuter = max(p.x, p.x * 0.5 + p.y * 0.8660254) - 0.68;
        float hexInner = abs(max(p.x, p.x * 0.5 + p.y * 0.8660254) - 0.38);
        d = min(d, max(hexOuter, -hexInner + 0.03));
        d = min(d, sdSegment(p, vec2(0.45, 0.0), vec2(0.94, 0.0)));
    }

    float crystalAlpha = 1.0 - smoothstep(strokeW * 0.55, strokeW * 1.45, d);
    float coreGlow = exp(-r * r * 5.0) * 0.42;
    float edgeHighlight = smoothstep(0.0, 0.04, strokeW - d) * 0.16;
    float shimmer = v_seed.w;
    vec3 col = mix(v_color.rgb, vec3(1.0, 0.88, 0.45), shimmer * 0.65) +
               vec3(edgeHighlight);
    float alpha = clamp(crystalAlpha + coreGlow, 0.0, 1.0) * (1.0 - smoothstep(0.88, 1.12, r));
    FragColor = vec4(col, v_color.a * alpha);
}
