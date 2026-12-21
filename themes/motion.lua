-- Try: RIFT_STYLE="$PWD/themes/motion.lua" ./build/rift
local rest = {at=1}
return {
  effect = "effects/settle.frag", -- remove to disable the optical overlay
  animations = {
    open = {duration_ms=240, keyframes={
      {at=0, y=18, scale=.88, opacity=.12},
      {at=.72, scale=1.015, ease="out-cubic"},
      rest,
    }},
    close = {preset="slide", duration_ms=150, ease="in-cubic"},
    retile = {preset="glide", duration_ms=220, ease="in-out"},
    focus = "pulse",
  },
}
