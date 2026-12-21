# Eidos status widgets (nested Rift)
The right side of the panel shows two read-only vector icons by default.
Wi-Fi reports a wireless interface's link state (not internet reachability).
Bluetooth reports whether a Bluetooth radio is unblocked in Linux rfkill
(not whether the controller is powered by BlueZ or a headset is connected).
With multiple devices an active link/unblocked radio wins. A slash means
off/disconnected; a dim icon with a dot means absent or unknown. Neither
uses the system bus, scans nearby devices, nor displays SSIDs, addresses,
peer names or notification content.

Click the status end of the bar for [quick settings](quick-settings.md). The optional `quick` field in the same Lua table configures the popover’s layout and native controls; it does not add more strip widgets.

## Make your own row in Lua
Copy the optional example [widgets.lua](../config/widgets.lua) to
`$XDG_CONFIG_HOME/rift/widgets.lua` (normally `~/.config/rift/widgets.lua`).
Use Mod+R (the reload binding) after changing it. Removing it restores the
two default icons; `return {}` hides all widgets. A rejected reload retains
the previous valid configuration. When full the row truncates at the right;
the status row leaves at least one third of the usable width for the workspace strip.

Each evaluation has only a fresh `status` table with `wifi` and `bluetooth`
(`on`, `off`, `unknown`) plus local integer `hour` and `minute`. Return an
ordered dense array of up to 8 widgets. No standard libraries, file I/O,
imports, shell, or callbacks. Limits: 16 KiB source, 512 KiB Lua heap and
50,000 VM instructions. Status is sampled about every five seconds;
unchanged results do not repaint.

```lua
local wifi_up = status.wifi == 'on'
return {
  'wifi', 'bluetooth',
  {icon='●', text=wifi_up and 'online link' or 'no Wi-Fi link', state=status.wifi},
  {image='battery-good', icon='▣'},
}
```

The status strip and quick settings share small monochrome symbols in their
respective theme foreground colors. `icon` accepts `wifi`, `bluetooth`,
`network`, `speaker`, `mute`, `bell`, `bell-off`, `keyboard`, `clock`,
`battery`, `sun`, `music` or `moon`. Other values are literal text (up to
16 UTF-8 bytes). The symbols add artwork, not data sources. For example,
`{icon="keyboard", text="ru"}` is a static label, not a layout monitor.
`text` is one plain UTF-8 line (up to 96 bytes), never markup. Optional
`state` selects on/off/unknown styling. Optional `image` still uses a
local named Linux PNG instead: it searches trusted XDG data roots for `icons/hicolor/{24x24,22x22,16x16,32x32,48x48,64x64}/{status,devices,apps}/NAME.png`
or `pixmaps/NAME.png`. A missing or rejected file falls back to the glyph or
text. The built-in symbols need no network access or icon font.

## Trusted Python adapter (optional)
Put a reviewed script such as [load.py](../config/widgets/load.py) in
`~/.config/rift/widgets/` (or the matching XDG config dir) and reference it:

```lua
return { 'wifi', {python='load.py', icon='≈', text='n/a', every=15} }
```

Set `RIFT_TRUST_PYTHON_WIDGETS=1` **when starting Rift** to opt into executing
these scripts. Off by default. Configuration and scripts must be small regular
files owned by you and not group/world writable; final symlinks are rejected. The adapter directory and its ancestors must also be trusted.
Only a .py basename is accepted. At most two adapters run per sample, serially
in a worker outside the Wayland event loop. Python 3 is optional; the fixed
`/usr/bin/python3` runs in isolated mode with site and bytecode disabled,
no shell, no application environment, no inherited application descriptors,
and no installer. Print one UTF-8 line of at most 96 bytes, optionally followed
by one newline. Default interval 30s; valid 5..3600s. A failing/disabled/
overlong adapter shows the configured placeholder (or ?) instead of stale data.
The worker limits stdout and terminates the child process group after 500 ms.
This is fault isolation, **not** a sandbox: trusted code runs with your user's
normal filesystem and network permissions. Do not copy unreviewed scripts here.

This is Rift's own widget API, not a freedesktop StatusNotifierItem/AppIndicator
host or an XEmbed tray. The strip does not discover apps' tray menus or provide notifications. System controls live only in the quick-settings card. Named PNG lookup is not
a full implementation of icon-theme inheritance.
