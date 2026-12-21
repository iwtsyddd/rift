# Eidos quick settings

Click the **status indicators at the end of the bar**. This opens a single card next to the top or bottom panel without reserving more work area or adding permanent buttons. The window count is not a trigger. The default shortcut is **Mod+S** (`quick_settings = Mod+s` in `keys.conf`); an older explicit binding for that chord wins. The card does not open over fullscreen clients or a popup/input grab.

Click a button to act. **Out** opens the default-output picker inside the same card; ✓ marks the current output. **Esc** returns from the picker or closes the card. Clicking outside dismisses it without forwarding that click to a client. Tab / Shift+Tab or arrows move through buttons; Enter / Space activates. Short outputs paginate. If the card cannot fit at all it stays closed.

### What the controls affect

Rift is nested. Sound, players, backlight and notification modes normally belong to **your existing Linux desktop**, not to an isolated Rift session. Nothing is changed by opening the card. There is no native DRM session, networking daemon, automatic package installation, background playback or mandatory new runtime library.

| Row | Data and actions |
|---|---|
| Sound | PulseAudio or PipeWire's Pulse server via `/usr/bin/pactl`. Shows peak channel volume and mute for the default sink; ±5 percentage points, rounded per-channel balance preserved, no extra amplification. Out lists up to 16 sink names; selection sets the server default. Moving existing streams is server policy, not a feature promised by Rift. |
| Music | `/usr/bin/playerctl` + session MPRIS. Reads the first listed usable player name, pins status/title and previous / play-pause / next to it. A player can reject a transport action. No players means no active controls. No thumbnails, cover URLs, downloads or media history. |
| Network | Read-only link state, not an Internet reachability test. Physical Ethernet and a connected Wi-Fi interface are identified from sysfs. `iw dev IFACE link` can add the current SSID and signal in dBm. If iw is absent/unavailable, NetworkManager's `nmcli` can supply the **connection profile name** instead. No Wi-Fi scans, saved passwords, IP probes or connection changes. |
| Bluetooth | rfkill plus BlueZ adapter power via optional `busctl`. With a powered adapter, `bluetoothctl devices Connected` reports names for its default controller; unavailable data stays unknown. No discovery, pairing, connection or power changes. |
| Brightness | First usable Linux `/sys/class/backlight` device. Missing device hides the row; insufficient direct write permission or missing `brightnessctl` leaves it read-only. Actions target that specific backlight and never set zero. No sudo, DDC/CI, probing external monitors or changing permissions. |
| Battery | First present system battery with a readable capacity and charging status. Skips peripheral batteries explicitly marked Device; no battery means no row. |
| Do not disturb | Only when a notification daemon already owns its bus name **and** `makoctl mode` works. Adds/removes only the `do-not-disturb` mode, not the other modes. Mako's own configuration must define what that mode does, e.g. `[mode=do-not-disturb]` with `invisible=1`. No notification contents, history or replacement daemon. See [makoctl](https://github.com/emersion/mako/blob/master/doc/makoctl.1.scd). |

Optional helpers are fixed executables in `/usr/bin`; missing ones degrade locally. Commands execute directly without a shell on the **existing widget worker**. Status-strip sampling remains unchanged. Quick adapters are read on opening, after actions and about every five seconds **while open**, never per frame. Closing discards card data and cancels further reads. An already executing user action may finish. A command has a 400 ms wall-clock budget and 16 KiB stdout limit; slow/broken services can appear unavailable. Only actions in the latest displayed worker snapshot can run. Unknown results don't synthesize success. No track, SSID, peer name, command output or device identifier is logged by the card.

### Lua order, visibility, icons and appearance

Use the existing [widgets.lua](../config/widgets.lua); its numeric entries remain bar widgets, and its optional `quick` field is the ordered card list. Omit a kind to hide it; `quick={}` requests an empty card. Older files without `quick` receive the seven defaults in the order shown above. Reload with Mod+R. The examples below can be used without any compositor restart.

```lua
-- ~/.config/rift/widgets.lua
return {
  'wifi', 'bluetooth',
  quick = {
    'audio',
    {kind='music', on='playing.svg', off='paused.svg', unknown='idle.svg'},
    'network', 'bluetooth', 'backlight', 'battery', 'dnd',
  },
}
```

Per-state image names use the existing bounded trusted **local** launcher icon loader (PNG plus SVG when built with librsvg + libxml2). A simple location is `~/.local/share/pixmaps/playing.svg`; no paths, remote URLs, inline XML or commands in the config. Missing/invalid art falls back to a glyph. The worker caches the selected icon. Style the card through the existing `style.lua` launcher properties: font, background, foreground, border, input/selected colours, outer/item radius, margin, fade duration and easing. For example:

```lua
-- ~/.config/rift/style.lua; merge this table with your current theme
return {
  border_active = '#8bc7c3',
  launcher = {
    radius = 12, item_radius = 6, duration_ms = 140,
    ease = 'out-cubic', background = '#171a21', foreground = '#edf2f7',
  },
}
```

### Verify without touching your desktop

Run CTest normally. The optional private input smoke uses the same headless parent as [the soak](../tests/soak/README.md), a dedicated session D-Bus, a synthetic MPRIS player, and a private PipeWire server with only two null sinks. It needs the local build dependencies, PipeWire with its Pulse module, dbus-daemon, dbus-python, playerctl, pactl, pw-metadata, Python/Pillow and grim. It never uses the host audio server, monitor, Bluetooth adapter controls, real input seat or Wayland socket.

```sh
parent_build=$(mktemp -d)
tests/soak/build-parent.sh "$parent_build"
python3 tests/soak/quick.py "$parent_build/rift-qa-parent" ./build/rift
```

The runner prints the scratch path with full-frame screenshots and a JSON report. It verifies bar click, volume/mute on the virtual default, configured output choice, all three playback methods, pointer dismissal, keyboard opening/closing and paint. This is not hardware integration or native-session validation.
