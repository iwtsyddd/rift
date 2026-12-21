// rift: flipbook
// An opening/retile/focus light sweep that fades completely at rest.
vec4 rift_effect(vec2 uv) {
    float x = 1.4 * rift_phase - 0.2;
    float band = 1.0 - smoothstep(0.0, 0.15, abs(uv.x + 0.17 * uv.y - x));
    float opacity = 0.32 * band * (1.0 - smoothstep(0.58, 1.0, rift_phase));
    return vec4(0.38, 0.68, 1.0, opacity);
}
