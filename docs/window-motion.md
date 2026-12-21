# Window animations

Try `RIFT_STYLE="$PWD/themes/motion.lua" ./build/rift` or copy the example
and its effects directory beside your own style. Mod+R reloads the theme.
No libraries or Lua code run per frame: the sandbox compiles the table into
bounded tracks. A running transition keeps its old track until it finishes.
Failed parsing or compilation leaves the last working setup in place.

```lua
return {animations={
  open="pop", close="fade",
  retile={preset="glide", duration_ms=220, ease="in-out"},
  focus={duration_ms=160, keyframes={
    {at=0, scale=.97, opacity=.7}, {at=.6, scale=1.01}, {at=1},
  }},
}}
```

- Events: open, close, retile and gain of focus. The default close fades
  linearly over 120 ms and shrinks uniformly to 97%, so the window begins
  to disappear on the first refresh. Focus motion is off by default and is
  suppressed while the window opens. Fullscreen and maximize snap to
  their real geometry. The legacy open/layout fields
  still work; a matching entry in `animations` overrides them. Use
  `"none"` or `duration_ms=0` for no animation.
- Presets: `fade`, `pop`, `slide`, `pulse`, `glide` (geometry-only
  retile). Override duration (0..2000 ms) or easing. Keys override the
  whole preset curve; they do not get merged point by point.
- Supply 2..16 keyframes with strictly increasing `at` from 0 to 1.
  Each key is independent: `x` and `y` are logical-pixel offsets
  (−2048..2048); `scale` is centered (.05..2); `opacity` is 0..1.
  Defaults: x=y=0 and scale=opacity=1. Retile's `progress` controls how
  far the cropping rectangle has traveled to its new tile (0..1; defaults to at).
  A key's `ease` describes its incoming segment; choices are `linear`,
  `in-cubic`, `out-cubic` (default), or `in-out` (smoothstep).
- Start close at the resting pose. End all other tracks at rest; retile
  also needs progress 0 and 1 at its ends. Unknown fields, excessive sizes,
  holes, missing endpoints and non-finite numbers reject a theme.
- Resizing moves a clip rather than resampling the client buffer. If a client
  has not redrawn after growth, the exposed area is empty and receives no
  client clicks. Only explicit visual zoom scales the image, equally on both
  axes. Hit testing follows the same transform. A close ghost is
  paint only: focus, input and client callbacks stop immediately. Rift
  references its last painted root buffer (no duplicate CPU pixel image)
  and can display up to four ghosts. Popups, separate subsurfaces, optical
  overlays and borders are not captured. Buffers above four megapixels
  or without a surviving texture close immediately. A rapid remap removes
  its own ghost. No idle animation timer remains once motion settles.

See [GLSL overlays](glsl-effects.md) for user-defined visual effects.

Two complete optional styles: [Kiln and Meniscus](style-presets.md).
