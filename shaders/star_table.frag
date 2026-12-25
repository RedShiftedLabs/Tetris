#version 450

layout(location = 0) in vec2 v_uv;

layout(location = 0) out vec4 data;

float hash(vec2 p) {
    vec3 q = fract(p.xyx * vec3(0.1031, 0.1030, 0.0973));
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

vec2 starCenter(vec2 id) {
    return 0.15 + 0.7 * vec2(hash(id + 7.0), hash(id + 19.0));
}

void main() {
    vec2 id = floor(gl_FragCoord.xy);
    data = vec4(hash(id), starCenter(id), hash(id + 4.0));
}
