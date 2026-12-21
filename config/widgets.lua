-- Optional example for ~/.config/rift/widgets.lua; without it just the two radios show.
local minute = status.minute < 10 and '0' .. status.minute or status.minute
return {
  'wifi', 'bluetooth',
  quick = {'audio','music','network','bluetooth','backlight','battery','dnd'},
  { icon = '◷', text = status.hour .. ':' .. minute },
  -- { image='battery-good', icon='▣', text='battery' }, -- local hicolor PNG with glyph fallback
  -- { python='load.py', icon='≈', text='n/a', every=15 }, -- explicit opt-in (see docs/widgets.md)
}
