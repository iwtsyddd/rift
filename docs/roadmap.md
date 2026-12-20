# Rift roadmap

## In the nested prototype

The C++ build has XDG windows, tiling, keyboard and pointer focus, shortcuts,
the built-in Eidos panel, app search and launch, reloadable Lua themes,
rounded outlines and window animations. Pixman is the default renderer;
opt-in Vulkan was tested on RX 6800 XT (RADV). The live nested tests cover
two real kitty clients, resizing, popups, focus, theme reload and a clean exit.
Eidos intentionally has no window titles, tabs or titlebar buttons.

## Remaining milestones

1. **09 · Close nested acceptance.** Implement and verify real fullscreen,
   including hiding the panel and reserving no space or clicks. Verify idle
   redraw behavior and repeat on the integrated build. Keep the existing
   two-kitty focus, resize, reload and popup regression checks.
2. **10 · Native Wayland session.** Add a separate one-output DRM/KMS + libinput
   backend. Test actual presentation, physical input, VT switching, suspend
   and safe exit on AMD first. Keep nested mode and leave login defaults alone.
3. **11 · Lock and hardware acceptance.** Implement session locking, verify
   input isolation and that a crashed lock client leaves the session locked.
   Test AMD and NVIDIA separately before treating Rift as a daily desktop.

Workspaces and pointer lock/confine are follow-on usability work, not
implemented features. Rust is deferred; the preserved sketch under
`experiments/rust-layout/` is not used by the C++ build.
