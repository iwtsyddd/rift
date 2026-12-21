-- Optional example for ~/.config/rift/widgets.lua; without it just the network and Bluetooth show.
local minute = status.minute < 10 and '0' .. status.minute or status.minute
return {
  'network', 'bluetooth',
  -- Omit quick for the built-in layout. Try replacing the line below with the table in
  -- docs/quick-settings.md to rearrange Eidos without editing C++.
  quick = {'audio','music','network','bluetooth','backlight','battery','dnd'},
  { icon = 'clock', text = status.hour .. ':' .. minute },
  -- { image='battery-good', icon='▣', text='battery' }, -- local hicolor PNG with glyph fallback
  -- { python='load.py', icon='≈', text='n/a', every=15 }, -- explicit opt-in (see docs/widgets.md)
}
