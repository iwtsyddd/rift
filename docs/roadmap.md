# Rift roadmap

## In the nested prototype

The C++ build has XDG windows, tiling, keyboard and pointer focus, shortcuts,
the built-in Eidos panel, app search and launch, reloadable Lua themes,
rounded outlines and window animations. Pixman is the default renderer;
opt-in Vulkan was tested on RX 6800 XT (RADV). The live nested tests cover
two real kitty clients, resizing, popups, focus, theme reload and a clean exit.
Eidos intentionally has no window titles, tabs or titlebar buttons.

## 09 · Nested acceptance complete

True fullscreen hides Eidos and releases its space and input area. Both the
XDG client path and Mod+F were tested in a live Wayland session. The integrated
Vulkan run included real kitty instances, Lua style reload and input isolation.
No new buffers were submitted to the parent in any of the three one-second
idle samples (empty, tiled and fullscreen).

On the RX 6800 XT test PC, with a 907 × 464 nested output and two idle kitty
windows, the Rift process used 10.75 MiB PSS on Pixman and 31.85 MiB on Vulkan.
These are RAM measurements for Rift alone, excluding the parent, apps and VRAM.

## 09.5 · Nested customization and input acceptance complete

- Lua motion tracks cover open, close, retile and focus. Optional GLSL
  overlays play with window events. [Kiln and Meniscus](style-presets.md)
  show two styles without changing the default.
- Eidos adds arithmetic, an offline emoji picker and opt-in local app icons.
  The panel shows read-only Wi-Fi and Bluetooth status and can run
  [custom widgets](widgets.md) in Lua or opt-in trusted Python.
- Hover focuses tiled windows by default. Terminals and literal command
  shortcuts are configurable in [keys.conf](../config/keys.conf).

The nested Wayland smoke passed on Pixman and RADV Vulkan (RX 6800 XT),
including real kitty clipboard round trips, window modes, focus and reloads.
No new buffers were submitted to the parent in any of the one-second idle
samples (empty, tiled and fullscreen). The widget smoke checked two live
adapter updates; a separate no-EGL build kept the chosen palette and Lua
motion without the overlay. These checks do not cover a DRM session,
physical input, suspend or another GPU.

In one side-by-side 907 × 464 run with two idle kitty windows, 09 → 09.5
Rift PSS was 11.14 → 11.64 MiB on Pixman and 31.78 → 25.34 MiB on Vulkan.
After 12 additional create/close cycles and reopening two windows, it was
11.66/24.67 MiB. This is a short default-style check of the Rift process
alone, excluding the parent, apps and VRAM.

## 0.09.6 · Nested workspace and shell controls

- Nine numbered workspaces on the nested output. Each keeps its focus and
  fullscreen/maximize state; sending the focused window stays on the source
  workspace. Implicit shortcuts yield to existing explicit keys.
- Eidos shows the current workspace and window count. Launcher results scroll
  in place with Page Up/Down and Home/End, and long queries keep their latest
  input visible.
- Passed 11 Release tests and live nested workspace, focus and long-list
  launcher checks. A 30-minute isolated Pixman run at 1280 × 720 verified
  91 workspace cycles, 10 Vim editing sessions and 6 terminal reopens.
  Rift used 23.36 MiB PSS at the last steady sample and 14.39 MiB after the
  clients closed. These figures exclude the parent compositor, apps and VRAM.
  This run does not cover DRM, physical input or Vulkan.

- In four fresh Pixman runs per version with two kitty clients, median
  Rift PSS was 18.18 MiB in both 09.5 and the earlier 09.6 development
  snapshot. This is a separate short comparison using the same output and
  workload on both snapshots; it predates the quick settings and floating changes.
- [Eidos quick settings](quick-settings.md) opens from the status indicators
  or Mod+S. It controls host audio and playback and shows read-only network
  and Bluetooth state; brightness, battery and Mako do-not-disturb depend
  on available host services or hardware. Restricted Lua tables can choose
  card order, widths, layout, icons, labels and native controls. They cannot
  run actions or add providers. The private smoke uses virtual audio sinks
  and a synthetic MPRIS player, not physical devices or live desktop services.
- [Floating windows](floating.md) can be toggled with Mod+V, moved with
  Mod+left-drag and resized with Mod+right-drag. A window keeps its floating
  rectangle across workspace and mode changes. Opt-in `float = app.id`
  rules match the exact, case-sensitive Wayland app ID at map time; initial
  maximize and fullscreen requests still take precedence. The nested
  integration fixture covers geometry, tiling neighbors, focus, remapping
  and a popup, not arbitrary app or desktop compatibility.

## 0.09.7 · Workspace strip and smoother window outlines

- [Eidos](eidos.md#workspace-strip) shows nine clickable workspace numbers.
  Active, occupied and empty workspaces look different. A very narrow panel
  shows one cycling control instead. The strip respects existing input grabs
  and fullscreen, and its accent, radius and occupancy marks are configurable.
- Window corners and the inner edge of their outlines are anti-aliased.
  Straight edges, theme settings and input regions stay unchanged.
- Clicks, focus and occupied-state changes were verified in isolated nested
  Pixman sessions. Dark and light corner captures were checked at 100% and
  with the parent compositor scaling the nested window to 125%. This does
  not verify native fractional rendering, Vulkan or a native DRM session.
- The unused Rust layout sketch was removed. The compositor build remains C/C++.

The version shown by `rift --version` is exactly `0.09.7`. Rift uses that
as a project version label, not a Semantic Versioning identifier.

## Remaining milestones

1. **10 · Native Wayland session.** Add a separate one-output DRM/KMS + libinput
   backend. Test actual presentation, physical input, VT switching, suspend
   and safe exit on AMD first. Keep nested mode and leave login defaults alone.
2. **11 · Lock and hardware acceptance.** Implement session locking, verify
   input isolation and that a crashed lock client leaves the session locked.
   Test AMD and NVIDIA separately before treating Rift as a daily desktop.

Eidos Lua configuration is not a stable extension API. Custom quick-settings
providers and broader host-service and client compatibility are not complete.
Pointer lock/confine is still deferred.
