#version 450

layout(location = 0) in vec2 v_uv;

layout(location = 0) out vec4 color;

layout(set = 2, binding = 0) uniform sampler2D starTable;

layout(std140, set = 3, binding = 0) uniform BackdropParams {
    vec4 blue;
    vec4 violet;
    vec4 viewTime;   // x = width, y = height, z = time, w = lightBlend (0=dark..1=frostLight)
    vec4 modeParams; // x = menu (0/1), y = intensity, z = danger, w = kingArena (0/1)
} u;

float hash(vec2 p) {
    vec3 q = fract(p.xyx * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

vec2 starCenter(vec2 id) {
    return 0.15 + 0.7 * vec2(hash(id + 7.0), hash(id + 19.0));
}

vec4 starData(vec2 id) {
    return vec4(hash(id), starCenter(id), hash(id + 4.0));
}

float lightFalloff(vec2 d) {
    return exp(-dot(d, d));
}

void main() {
    vec2 size = u.viewTime.xy;
    float time = u.viewTime.z;
    float lightBlend = clamp(u.viewTime.w, 0.0, 1.0);
    bool menu = u.modeParams.x > 0.5;
    float intensity = u.modeParams.y;
    float danger = u.modeParams.z;
    bool kingArena = u.modeParams.w > 0.5;

    vec2 uv = v_uv;
    vec2 pixel = floor(uv * size);
    float unit = max(0.7, min(size.x, size.y) / 800.0);
    float wing = smoothstep(0.08, 0.48, abs(uv.x - 0.5));

    vec3 darkSky = kingArena ? vec3(0.042, 0.018, 0.052) : vec3(0.028, 0.024, 0.074);
    vec3 lightSky = kingArena
                  ? mix(vec3(0.84, 0.87, 0.96), vec3(0.96, 0.88, 0.82), 0.35)
                  : mix(vec3(0.80, 0.88, 0.98), vec3(0.93, 0.96, 1.00), clamp(uv.y, 0.0, 1.0));
    vec3 sky = mix(darkSky, lightSky, lightBlend);
    vec3 accentA = u.blue.rgb;
    vec3 accentB = u.violet.rgb;
    if (!menu) {
        accentA = mix(u.blue.rgb, vec3(0.95, 0.56, 0.18),
                      smoothstep(0.25, 0.72, intensity));
        accentB = mix(u.violet.rgb, vec3(0.93, 0.14, 0.40),
                      smoothstep(0.35, 1.0, max(intensity, danger)));
        if (kingArena) {
            accentA = vec3(1.0, 0.76, 0.18);
            accentB = vec3(0.90, 0.12, 0.30);
        }
    }

    vec3 aura = accentA * lightFalloff((uv - vec2(0.35, 0.65)) * vec2(2.8, 2.5))
              + accentB * lightFalloff((uv - vec2(0.75, 0.56)) * vec2(3.0, 2.7));
    float auraSign = mix(1.0, -0.35, lightBlend);
    sky += aura * (menu ? 0.16 : (0.075 + 0.045 * intensity)) * auraSign;

    if (!menu) {
        float waveA = sin(uv.x * 5.2 + time * 0.32 + cos(uv.y * 3.1 - time * 0.18));
        float waveB = cos(uv.x * 7.8 - time * 0.24 + sin(uv.y * 4.4 + time * 0.14));
        float aurora = smoothstep(0.0, 1.0, 0.5 + 0.3 * waveA + 0.2 * waveB)
                     * smoothstep(0.24, 0.92, uv.y) * wing;
        vec3 auroraTint = mix(mix(accentA, accentB, 0.5 + 0.5 * waveA),
                              vec3(0.45, 0.72, 0.98), lightBlend * 0.5);
        sky += auroraTint * aurora * (kingArena ? 0.095 : 0.065) * mix(1.0, 0.55, lightBlend);

        const float horizonY = 0.36;
        if (uv.y < horizonY) {
            float dy = max(0.014, horizonY - uv.y);
            float z = 0.28 / dy;
            float aspect = size.x / max(1.0, size.y);
            vec2 grid = vec2(
                (uv.x - 0.5) * aspect * z * 1.45,
                z * 0.75 + time * (0.48 + intensity * 1.15 + danger * 0.85));
            vec2 cell = abs(fract(grid) - 0.5);
            float aa = clamp(0.018 * z, 0.012, 0.14);
            float lineX = 1.0 - smoothstep(0.0, aa, 0.5 - cell.x);
            float lineZ = 1.0 - smoothstep(0.0, aa * 1.2, 0.5 - cell.y);
            float gridMask = max(lineX, lineZ);
            float distFade = smoothstep(0.0, 0.16, dy) * smoothstep(22.0, 1.4, z);
            vec3 floorHue = mix(accentA, accentB,
                                clamp(z * 0.08 + danger * 0.5, 0.0, 1.0));
            sky = mix(sky + floorHue * gridMask * distFade * (kingArena ? 0.16 : 0.11),
                      mix(sky, vec3(0.54, 0.68, 0.88), gridMask * distFade * 0.22),
                      lightBlend);
            sky += mix(accentA, accentB, 0.35) * exp(-dy * 15.0)
                 * (kingArena ? 0.12 : 0.075) * mix(1.0, 0.45, lightBlend);
        } else {
            sky += mix(accentA, accentB, 0.5)
                 * exp(-(uv.y - horizonY) * 14.0) * (kingArena ? 0.10 : 0.055)
                 * mix(1.0, 0.45, lightBlend);
        }

        if (danger > 0.05) {
            float dangerPulse = 0.65 + 0.35 * sin(time * (5.0 + 5.0 * danger));
            sky += vec3(0.89, 0.10, 0.34) * danger * dangerPulse
                 * (0.055 * wing + 0.025);
        }
    }

    vec2 field = pixel / (46.0 * unit);
    vec2 id = floor(field);
    ivec2 cellId = ivec2(id);
    ivec2 tableDims = textureSize(starTable, 0);
    vec4 star = (cellId.x >= 0 && cellId.y >= 0 &&
                 cellId.x < tableDims.x && cellId.y < tableDims.y)
              ? texelFetch(starTable, cellId, 0) : starData(id);
    vec2 delta = abs(fract(field) - star.yz) * 46.0;
    bool sparkle = star.x > 0.954;
    if (max(delta.x, delta.y) < 1.5 || sparkle) {
        vec2 d = abs(fract(field) - starCenter(id)) * 46.0;
        float radius = max(d.x, d.y);
        float shine = 1.0 - smoothstep(0.4, 1.4, radius);
        if (sparkle) {
            shine += (1.0 - smoothstep(0.3, 1.1, min(d.x, d.y)))
                   * (1.0 - smoothstep(2.0, 5.0, radius));
            shine += 0.28 * exp(-0.05 * dot(d, d));
        }
        vec3 tint = kingArena
                  ? mix(vec3(1.0, 0.80, 0.28), vec3(1.0, 0.32, 0.45), star.w)
                  : mix(vec3(0.51, 0.59, 1.0), vec3(1.0, 0.63, 0.97), star.w);
        tint = mix(tint, vec3(0.92, 0.97, 1.0), lightBlend * 0.75);
        float pulse = 0.3 + 0.25 * sin(star.x * 100.0 + time * 1.5);
        sky += tint * min(1.0, shine) * (pulse + (sparkle ? 0.5 : 0.0))
                    * (menu ? 1.0 : (kingArena ? 0.58 : 0.42))
                    * mix(1.0, 0.35, lightBlend);
    }

    if (!menu && kingArena && time > 0.0) {
        vec2 emberUv = vec2(pixel.x, pixel.y - time * 38.0 * unit) / (34.0 * unit);
        vec2 eid = floor(emberUv);
        vec2 ed = abs(fract(emberUv) - starCenter(eid + 41.0)) * 34.0;
        float eSeed = hash(eid + 73.0);
        if (eSeed > 0.78 && max(ed.x, ed.y) < 2.4) {
            float glow = exp(-0.35 * dot(ed, ed));
            sky += mix(accentA, accentB, fract(eSeed * 13.0)) * glow * wing * 0.38;
        }
    }

    float block = floor(26.0 * unit);
    if (menu && pixel.y < 7.0 * block) {
        vec2 cell = floor(pixel / block);
        float side = pow(abs(uv.x * 2.0 - 1.0), 2.0);
        float skyline = 1.0 + floor((1.0 + side * 6.0) * hash(vec2(cell.x, 7.0)));
        float inset = min(min(mod(pixel.x, block), mod(pixel.y, block)),
                          min(block - mod(pixel.x, block), block - mod(pixel.y, block)));
        if (cell.y < skyline && inset > 1.0) {
            vec3 hue = mix(u.blue.rgb, u.violet.rgb, hash(cell + 13.0));
            vec3 blockAdd = hue * (0.10 + 0.16 * hash(cell)) * (1.0 - smoothstep(0.0, 8.0, cell.y));
            sky = mix(sky + blockAdd,
                      mix(sky, hue * 0.72 + vec3(0.45), 0.16 * (1.0 - smoothstep(0.0, 8.0, cell.y))),
                      lightBlend);
        }
    }
    color = vec4(sky, 1.0);
}
