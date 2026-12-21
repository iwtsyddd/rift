# Rift roadmap

## Current state

Rift is a working nested compositor for one output. Native Wayland apps run
inside its window, while the host compositor still owns the display and input
devices. The [documentation](README.md) covers the workflow and configuration;
the [nested smoke test](nested-smoke.md) describes how to verify it.

An opt-in [text-VT implementation](native.md) connects one DRM/KMS output and
a libinput seat. It has not yet been validated on physical hardware. Session
locking is not implemented.
The milestones below define what to verify before treating Rift as a standalone
desktop, not release dates.

## Next milestones

### 10 · Native Wayland session

1. Keep the new text-VT backend opt-in and retain nested mode for testing.
   Leave existing login defaults unchanged.
2. On AMD hardware, verify that a real Wayland client presents on the monitor
   and receives physical keyboard and pointer input.
3. Verify VT switch away and back, suspend/resume, and clean exit to the
   previous session or TTY. Test recovery from startup and runtime failure
   before recommending an unattended or default login.

Nested presentation does not count toward native acceptance.

### 11 · Session locking and hardware validation

1. Implement session locking for the native backend. Verify that unlocked
   clients receive neither input nor presentation while the session is locked.
2. Verify that the session stays locked if the lock client crashes, and that
   VT switching and suspend/resume do not expose the unlocked session.
3. Repeat native display, input, recovery and lock checks on AMD and NVIDIA.
   Report each tested configuration separately before calling Rift ready for
   daily use.

### Deferred scope

A stable Eidos extension API, custom quick-settings providers, pointer lock and
confinement, and broader host-service and client compatibility are not
implemented. Rift does not claim Hyprland config or plugin compatibility.
Past work on other compositors is not acceptance evidence for Rift.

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
