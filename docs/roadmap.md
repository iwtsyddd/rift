# Rift roadmap

## 0.10.0 · Standalone session

Rift can start directly from a local text VT with `rift --native`. The
[launch guide](native.md) covers seat access and recovery. Nested Wayland
remains supported for development and safe testing. Neither path requires
Hyprland specifically.

- **Native display and input.** DRM/KMS and libinput via wlroots/libseat,
  one output, configurable XKB layouts, VT switching, output reattachment
  and lifecycle diagnostics. Physical checks on RX 6800 XT covered display,
  input and returning to the same Rift session after switching VTs.
- **Window management.** Drag a shared edge to resize tiles and drag floating
  window edges to resize them. Modifier-drag moves tiled windows with a live
  preview and a drop target. Tile allocation respects client minimum sizes;
  restored maximized windows do not hide neighbors. Closing fades promptly.
- **Frame pacing.** Keep individual scroll samples in nested mode, skip
  undamaged tile content and report both presented and discarded client
  frames. [Pacing results](frame-pacing-results.md) distinguish real DRM/KMS
  captures, isolated tests, and idle gaps; they are not a high-refresh
  hardware qualification.
- **Clipboard and screenshots.** Print Screen copies the full output to
  the clipboard. Repeated captures release temporary buffers and bound
  queued clipboard data.
- **Eidos.** Configurable left, center and right widgets; focused window
  title and CPU icon; Lua panel frames and drawing layers anchored to
  widget groups and workspaces. See [styles and layers](eidos.md).
- **Memory.** `rift --stats` reports process PSS and DRM resident VRAM.
  Wallpaper quality can preserve the original texture or fit it within
  Full HD. Optional [wlroots staging reclaim](../tools/wlroots/README.md)
  frees idle staging memory at the cost of a slower first upload afterward.
  It is not enabled by default.

## 0.10.1 · Eidos desktop integration and input polish

- **Session D-Bus.** Eidos can host freedesktop StatusNotifierItem /
  AppIndicator tray entries and `org.freedesktop.Notifications` cards. Native
  sessions enable integration by default when a session bus is available;
  nested sessions keep it off unless `RIFT_EIDOS_BUS=1` is set. Legacy XEmbed
  tray icons, notification history, sound and rich markup are not supported.
  On bus loss Eidos clears stale state and reconnects with backoff; old actions
  are not replayed. Menus honor application-provided separators and highlight
  enabled rows on hover; these visuals are [themeable](eidos-desktop.md).
- **Notification themes.** Lua themes can resolve bounded application icons,
  style urgency, arrange decorative card layers and animate entry/exit. See
  [tray and notifications](eidos-desktop.md), [theme fields](notifications-style.md)
  and [icon resolution](notice-icons.md).
- **Keyboard and capture.** `style.lua` configures repeat rate and initial
  delay, while window shortcuts stay one-shot. `Ctrl+Shift+S` freezes one
  cursor-free frame at activation and selects a region for PNG clipboard capture
  without suspending clients; selection requires a normal, scale-1 output.
- **Window state.** Manually adjusted floating mode and geometry survive
  eligible single-window role recreation within the same Wayland connection.
  Tiled state and supported WM capabilities are advertised to clients; an
  opt-in Qt Wayland decoration setting applies only to child launches.
  See [floating windows](floating.md), [runtime settings](config.md) and the
  [XDG capability details](xdg-lifecycle.md#tiled-state-and-capabilities).
- **Trusted widget adapters.** Python adapters receive the non-empty session
  bus address when configured, allowing reviewed MPRIS widgets to see players
  on the same bus. They remain opt-in and run with the user's permissions.
- **Launcher and Wayland environment.** Desktop-entry catalog scanning runs
  off the compositor thread. Launcher search and hotkey-spawned apps receive
  the active Rift display and consistent session variables.
- **Presentation feedback.** Transparent or uncertain overlays no longer
  erase client presentation coverage; only pixels proven opaque do.

Validation: 32/32 combined CTest checks passed across nested and native fixtures. Separate checks used native headless Vulkan on RX 6800 XT / RADV and
nested/native Pixman; ARGB, opaque and toast feedback plus precise axis groups
were exercised. These fixture tests do not qualify the new features on a
physical TTY or establish broad hardware support.

## Next milestones

1. Qualify more hardware: suspend/resume, repeated VT switches, monitor hotplug
   and failure recovery on AMD and NVIDIA. Measure pacing and memory across
   refresh rates with real clients.
2. Add native session locking and verify that lock-client failure, VT switches
   and suspend/resume never reveal the unlocked session.
3. Validate multi-output behavior and login/session integration before
   recommending Rift for unattended or default login.

A stable Eidos extension API, custom quick-settings providers, pointer lock
and confinement, XWayland and broad Hyprland config/plugin compatibility
are outside this milestone.

## Nested milestone history

When bumping the project version, update `RIFT_VERSION` in `CMakeLists.txt`
and add the matching milestone and validation notes here in the same commit.

| Milestone | What was verified |
| --- | --- |
| 09 | Real kitty clients, XDG fullscreen and Mod+F, theme reload and input isolation. An integrated Vulkan run submitted no new parent buffers in three one-second idle samples (empty, tiled and fullscreen). |
| 09.5 | Native Wayland clipboard round trips, window modes, focus and reloads in nested Pixman and RADV Vulkan on RX 6800 XT. Widget smoke saw two live adapter updates; a no-EGL build kept palette and motion without shader overlays. |
| 0.09.6 | 11 Release tests and live workspace, focus and long-list launcher checks. A 30-minute isolated Pixman soak covered 91 workspace cycles, 10 Vim editing sessions and six terminal reopens. Quick-settings smoke used virtual audio and synthetic MPRIS; the floating-window fixture covered geometry, focus, remapping and a popup. |
| 0.09.7 | Isolated nested Pixman checks covered workspace strip clicks, focus and occupied state. Dark and light corner captures were checked at 100% and at 125% host scaling, not native fractional rendering. |
| 0.09.8 | Balanced splits replace the fixed right-hand stack, stale client buffers are clipped instead of stretched, and the default close fades in 140 ms. Four real kitty clients, delayed redraws and close cleanup were verified in isolated Pixman and RADV Vulkan on RX 6800 XT. |
| 0.09.9 | Eidos uses compact monochrome status icons. [Local PNG wallpapers](eidos.md#wallpaper) support centered cover and theme reload. Isolated 1080p tests on Pixman and RADV Vulkan verified resizing, transparency, fallback after an invalid reload and no extra redraws at idle. GLSL hot reload compiles asynchronously; the launcher calculator, emoji picker and Python widgets are optional at build time. |
| 0.09.10 | Eidos shows only the current and occupied workspaces and labels the active network transport and host keyboard layout. Nested keyboard forwarding handles host layout changes and focus. [Runtime settings](config.md) select the renderer and UI language. Reapplying unchanged 4K wallpaper preserves pixel output with lower process PSS after repeated reloads on Pixman and RADV. Isolated Wayland checks and 16 build tests passed; the native session remains planned. |

### Historical memory measurements

These are Rift process PSS measurements, excluding the parent compositor,
clients and VRAM. Rows describe separate runs and should not be compared as
one benchmark.

| Run | Setup | Rift PSS |
| --- | --- | --- |
| 09 baseline | RX 6800 XT, 907 × 464, two idle kitty windows | 10.75 MiB Pixman; 31.85 MiB Vulkan |
| 09 → 09.5 comparison | Side by side at 907 × 464, two idle kitty windows | Pixman 11.14 → 11.64 MiB; Vulkan 31.78 → 25.34 MiB. On 09.5 after 12 additional create/close cycles and reopening two windows: 11.66/24.67 MiB. |
| 09.5 vs. early 09.6 development | Four fresh Pixman runs per snapshot, same output and two kitty clients; predates quick settings and floating | Median 18.18 MiB on both snapshots |
| 0.09.6 soak | Isolated Pixman, 1280 × 720, 30 minutes | 23.36 MiB at the final steady sample; 14.39 MiB after clients closed |
