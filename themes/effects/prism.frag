// Rift effect API 1. uv starts at the top-left.
// The result is a straight RGBA overlay, not a sample of the client buffer.
vec4 rift_effect(vec2 uv) {
    vec2 p = uv - 0.5;
    float bloom = 1.0 - smoothstep(0.0, 0.7, length(p + vec2(0.23, 0.35)));
    float rim = smoothstep(0.36, 0.50, max(abs(p.x), abs(p.y)));
    vec3 color = mix(vec3(0.23, 0.30, 0.95), vec3(0.31, 0.86, 0.78), uv.x);
    return vec4(color, 0.11 * bloom + 0.14 * rim);
}
