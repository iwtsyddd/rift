// rift: flipbook
// An impression in the clay: a broad arc skims the upper lip, then vanishes.
vec4 rift_effect(vec2 uv) {
    float t = rift_phase;
    float edge = 1.0 - smoothstep(0.012, 0.095, uv.y);
    float d = length((uv - vec2(0.16, -0.07)) * vec2(0.90, 1.80));
    float stamp = 1.0 - smoothstep(0.035, 0.115, abs(d - mix(0.13, 0.80, t)));
    float fade = 1.0 - smoothstep(0.44, 1.0, t);
    return vec4(1.0, 0.70, 0.41, 0.36 * edge * stamp * fade);
}
