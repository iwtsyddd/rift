# Lua style: GLSL window overlays

Set `effect = "effects/prism.frag"` in your Rift style table and copy
[`prism.frag`](../themes/effects/prism.frag) to that subdirectory alongside
the style file. Removing the field disables the effect. Use the style reload
shortcut to apply edits. Hot reload compiles changed GLSL in a separate worker
while the current style remains active. A compile error or timeout keeps the
previous style and effect. A newer reload supersedes an unfinished one.

An effect file is a GLSL ES 1.00 fragment snippet. It declares
`vec4 rift_effect(vec2 uv)` (no `#version` or `main`). `uv` is normalized
left-to-right and top-to-bottom. Return straight RGBA in the range [0, 1];
Rift clamps and premultiplies it. Transparent pixels do nothing. The overlay
sits above tiled content, inside its rounded shape, beneath its border and
popups. It is not applied in maximize or fullscreen. Only use effects you
trust.

Rift compiles changed source in a separate process with an approximately
2.5-second budget. The EGL/GLES2 worker bakes a static 128 × 128 overlay and
exits; wlroots composites the same cached texture in Pixman and Vulkan.
There is no dedicated EGL context or shader evaluation each frame. EGL
may use hardware or a software driver depending on the machine. With
GLSL support enabled, invalid GLSL, a runtime EGL failure, or a failed
texture upload retains the last working style (unfiltered at first launch).
Builds without EGL/GLES2 still apply the rest of the selected style and
skip its effect with a warning. To explicitly disable GLSL support, build
with `-DRIFT_ENABLE_GLSL=OFF` in a fresh build directory.

This is a procedural overlay API, not a post-processing pipeline. There are
no client textures, framebuffer feedback, time uniforms, pointer inputs or
custom vertex shaders. An animated window moves/resizes the cached overlay
with its rounded tile; it does not rerun GLSL.

For an event-driven effect, put the exact comment `// rift: flipbook` on
the first line and use `rift_phase` in your GLSL. See
[`settle.frag`](../themes/effects/settle.frag). Rift precomputes 16 frames
in the same 128 × 128 texture, reducing each frame to 30 × 30 useful
texels with duplicated border texels to avoid bilinear color bleed.
The phase is 0 at the start of a window animation and 1 while idle. Use
a smooth, low-frequency pattern at this resolution. This feature follows
window motion; it does not loop, subscribe to an independent clock, or
apply GLSL to close snapshots.
