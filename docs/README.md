# Rift documentation

## Run Rift

- [Build and run](build.md): dependencies, renderer selection and current limits.
- [Runtime configuration and UI language](config.md): renderer options and local dictionaries.
- [Experimental text-VT mode](native.md): DRM/KMS, libinput, local seat and hardware acceptance.
- [Keyboard and focus](seat.md): repeat timing, command bindings, screenshots, terminal and workspaces.
- [Pointer](pointer.md) and [floating windows](floating.md): mouse behavior, window geometry and float rules.

## Configure Eidos

- [Eidos shell](eidos.md): launcher, app icons and the workspace strip.
- [Desktop integration](eidos-desktop.md): session D-Bus tray items, app menus and notifications.
- [Notification theme API](notifications-style.md) and [icon resolution](notice-icons.md): card styles, urgency and trusted icon sources.
- [Quick settings](quick-settings.md) and [widgets](widgets.md): host controls, status and custom panel entries.
- [Style presets](style-presets.md), [window motion](window-motion.md) and [GLSL overlays](glsl-effects.md): palette, layout, animations and optional shaders.

## Develop and verify

- [Nested smoke test](nested-smoke.md): verify visible client frames, keyboard input, resize and shutdown.
- [XDG lifecycle](xdg-lifecycle.md): tiled-edge hints and the window-manager capabilities Rift advertises to clients.
- [Soak tests](../tests/soak/README.md): window lifecycle and longer test runs.
- [Roadmap](roadmap.md): completed milestones and remaining work for daily use.
