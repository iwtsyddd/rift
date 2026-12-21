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

## 09.5 · Customization and desktop ergonomics (in progress)

- Window motion: Lua-defined tracks, keyframes and easing; optional GLSL effects
  with a documented rendering contract and a safe fallback.
- Eidos launcher: broader local icon support (still opt-in), emoji picker, and
  arithmetic with `/`, `*`, `+`, `-`, parentheses and standard precedence.
- Window control: focus on pointer entry, configurable terminal shortcuts and
  user-defined bindings, without interfering with modal keyboard input.
- Eidos panel: Wi-Fi and Bluetooth indicators plus reusable providers and
  user-defined widgets in Lua and optional Python.
- Acceptance: keep the current nested workflow; verify the new paths with real
  Wayland clients and test software fallback separately from GPU effects.

## Remaining milestones after 09.5

1. **10 · Native Wayland session.** Add a separate one-output DRM/KMS + libinput
   backend. Test actual presentation, physical input, VT switching, suspend
   and safe exit on AMD first. Keep nested mode and leave login defaults alone.
2. **11 · Lock and hardware acceptance.** Implement session locking, verify
   input isolation and that a crashed lock client leaves the session locked.
   Test AMD and NVIDIA separately before treating Rift as a daily desktop.

Workspaces and pointer lock/confine are follow-on usability work, not
implemented features. Rust is deferred; the preserved sketch under
`experiments/rust-layout/` is not used by the C++ build.
