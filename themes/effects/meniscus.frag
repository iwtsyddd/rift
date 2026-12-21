// rift: flipbook
// Two angled glints ride opposite edges. The center and idle frame stay clear.
// No backdrop sample is available in this ABI.
vec4 rift_effect(vec2 uv) {
    float t = rift_phase;
    vec2 inset = min(uv, 1.0 - uv);
    float rim = 1.0 - smoothstep(0.005, 0.086, min(inset.x, inset.y));
    float axis = uv.x + 0.36 * uv.y;
    float key = 1.0 - smoothstep(0.035, 0.24, abs(axis - mix(0.08, 1.28, t)));
    float fill = 1.0 - smoothstep(0.040, 0.23, abs(axis - mix(1.13, 0.35, t)));
    vec3 pearl = mix(vec3(0.57, 0.89, 0.98), vec3(1.0, 0.85, 0.75), fill);
    float fade = 1.0 - smoothstep(0.54, 1.0, t);
    return vec4(pearl, rim * (0.50 * key + 0.24 * fill) * fade);
}
