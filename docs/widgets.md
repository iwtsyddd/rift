# Eidos status widgets (nested Rift)
The right side of the panel shows two read-only vector icons by default.
The Network icon follows the same link status as the quick card. It shows
Ethernet or Wi-Fi when a physical link is active. When both are up, it prefers
the live physical default interface with the lowest metric (IPv4 first, then
IPv6). Without a usable physical default, it falls back to live carrier
(Ethernet before Wi-Fi). A virtual device such as a VPN cannot masquerade as
Ethernet. If only a virtual default is known, the icon is generic. Route
selection is inferred from the Linux main table, not a per-packet policy
routing or VPN egress check. Link state is not Internet reachability.

Bluetooth reports whether a Bluetooth radio is unblocked in Linux rfkill
(not whether the controller is powered by BlueZ or a headset is connected).
A slash means off/disconnected; a dim icon with a dot means unknown. The strip
uses no extra commands, system bus, scans, or Internet probes and shows no
interface names, SSIDs, addresses or peer names.

Click the status end of the bar for [quick settings](quick-settings.md). The optional `quick` field in the same Lua table configures the popover’s layout and native controls; it does not add more strip widgets.

## Make your own row in Lua
Copy the optional example [widgets.lua](../config/widgets.lua) to
`$XDG_CONFIG_HOME/rift/widgets.lua` (normally `~/.config/rift/widgets.lua`).
Use Mod+R (the reload binding) after changing it. Removing it restores the
two default icons; `return {}` hides all widgets. A rejected reload retains
the previous valid configuration. When full the row truncates at the right;
the status row leaves at least one third of the usable width for the workspace strip.

Each evaluation has only a fresh `status` table with `network`, `wifi`, and
`bluetooth` (`on`, `off`, `unknown`), `network_type` (`ethernet`, `wifi`,
`other`, `none`), and local integers `hour` and `minute`. Return an
ordered dense array of up to 8 widgets. No standard libraries, file I/O,
imports, shell, or callbacks. Limits: 16 KiB source, 512 KiB Lua heap and
50,000 VM instructions. Status is sampled about every five seconds;
unchanged results do not repaint.

```lua
local wifi_up = status.wifi == 'on'
return {
  'network', 'bluetooth',
  {icon='●', text=wifi_up and 'Wi-Fi link' or 'no Wi-Fi link', state=status.wifi},
  {image='battery-good', icon='▣'},
}
```

Use the bare string `'wifi'` instead of `'network'` for the legacy Wi-Fi-only
monitor, which ignores Ethernet. Existing explicit Wi-Fi-only configurations
are unchanged.

The status strip and quick settings share small monochrome symbols in their
respective theme foreground colors. `icon` accepts `wifi`, `bluetooth`,
`network`, `ethernet`, `speaker`, `mute`, `bell`, `bell-off`, `keyboard`, `clock`,
`battery`, `sun`, `music`, `moon` or `cpu`. Other values are literal text (up to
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
no shell, no inherited application descriptors, and no installer. The
adapter receives fixed `PATH` and `LANG` plus Rift’s nonempty
`DBUS_SESSION_BUS_ADDRESS`, if set, so a trusted MPRIS widget can see
players on the same session bus. Other application environment variables
are not inherited. Print one UTF-8 line of at most 96 bytes, optionally followed
by one newline. Default interval 30s; valid 5..3600s. A failing/disabled/
overlong adapter shows the configured placeholder (or ?) instead of stale data.
The worker limits stdout and terminates the child process group after 500 ms.
This is fault isolation, **not** a sandbox: trusted code runs with your user's
normal filesystem and network permissions. Do not copy unreviewed scripts here.

This Lua API configures the status strip; it is separate from the
freedesktop StatusNotifierItem/AppIndicator tray and notification service
described in [Eidos desktop integration](eidos-desktop.md). The strip itself
does not discover tray menus or provide notifications. System controls live in
the quick-settings card. Named PNG lookup is not a full implementation of
icon-theme inheritance.

### Placing widgets

A Lua widget table can set `position='left'`, `'center'` or `'right'`.
The same field works on a Python adapter or on a built-in source, e.g.
`{builtin='network', position='left'}`. Existing entries (including the
bare network and Bluetooth names) stay on the right. Array order within a
zone is preserved. Left widgets go before workspaces; center widgets stay
centered on the output rather than moving when another label changes. Place a
clock and a track title in the same zone to control their relative order.
Each zone is clipped to its budget on narrow screens so that workspaces and
status hit regions never overlap.

With `panel.focus_header = true` in the style, the workspace numbers instead
own the physical center. Left widgets (e.g. CPU and media) then sit immediately
before the workspaces, center widgets (e.g. a clock) immediately after them,
and right widgets stay anchored at the right edge.

```lua
return {
  {icon='music', text='No media', position='left', python='music.py', every=5},
  {icon='clock', text=status.hour..':'..(status.minute<10 and '0' or '')..status.minute, position='center'},
  'network', 'bluetooth',
}
```
