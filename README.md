# Rift

Rift is a tiling Wayland compositor that runs **inside** your existing Linux
Wayland desktop. Windows tile in opening order. Eidos, its built-in shell,
handles app search and a small status panel. No desktop settings need to change.

Rift 09.6 adds nine numbered workspaces and smoother keyboard navigation for
long Eidos launcher results. It remains a single-output nested compositor.

## Run it

Build from a terminal on a Wayland desktop, not from a TTY. Build requirements:
a C++20 and C11 compiler, CMake 3.20+, Ninja, pkg-config, wlroots **0.20.2+ in
the 0.20 series**, Wayland client/server (client 1.24+), Wayland protocols and
scanner, Lua 5.4 or 5.5, PangoCairo, GIO (gio-unix), Pixman and xkbcommon.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
env -u WAYLAND_SOCKET ./build/rift
```

Open a terminal with **Super+Enter** inside the Rift window (defaults to
kitty). If the host intercepts Super, launch with
`env -u WAYLAND_SOCKET RIFT_MOD=alt ./build/rift`. Quit by closing Rift's
outer window.

Pixman is the default renderer. To opt in to wlroots Vulkan, set
`RIFT_RENDERER=vulkan`. Optional build dependencies: EGL + GLES2 for GLSL
effects and librsvg 2.52+ + libxml2 for SVG launcher icons. For a private
wlroots prefix, manual client connection, or Vulkan requirements, see
[the nested smoke guide](docs/nested-smoke.md). Run unit tests with
`ctest --test-dir build --output-on-failure`.

## Controls

| Default | Action |
| --- | --- |
| Mod+Enter / Mod+T | Open your terminal |
| Mod+Space | Search installed apps in Eidos |
| Mod+S / click the status icons | Open Eidos quick settings |
| Mod+J / Mod+K | Cycle focus on the current workspace; hovering also focuses by default |
| Mod+1…9 | Switch workspace |
| Mod+Shift+1…9 | Send the focused window to another workspace without following |
| Mod+Q | Ask the focused window to close |
| Mod+M / Mod+F | Maximize with the panel visible / go fullscreen |
| Mod+V | Toggle floating for the focused window |
| Mod+R | Reload keys, style and widgets |

`Mod` is Super unless overridden. Copy [keys.conf](config/keys.conf) to
`${XDG_CONFIG_HOME:-$HOME/.config}/rift/` to change shortcuts, choose another
terminal (for example `terminal_command = foot --title "Rift terminal"`), set
`focus_follows_mouse = false` for click-only focus, or bind a literal command:

```ini
exec Mod+Shift+b = firefox --private-window
```

Commands are executable + arguments, not shell expressions. Existing explicit
shortcuts take precedence over implicit workspace defaults. See
[keyboard and focus](docs/seat.md#numbered-workspaces) for remapping. Run
`./build/rift --list-bindings` to see what a new process will load.

## Eidos

- **Launcher:** type an app name, use ↑/↓ to select, and press Enter to launch.
  Page Up/Down moves by the visible result count; Home/End jumps to the first
  or last result.
  Try `=(2 + 3) * -4` for arithmetic or `:wave` for emoji. Enter copies the
  result or emoji to Rift's clipboard, not the host clipboard. Esc cancels.
  Local app icons are opt-in: set `launcher.show_icons` in your style.
- **Panel:** shows the workspace number, its window count and read-only Wi-Fi /
  Bluetooth indicators. Add Lua widgets or opt in to your own trusted Python adapters.
  Click the indicators for [quick settings](docs/quick-settings.md): sound, playback, links and optional hardware rows. See [widgets](docs/widgets.md) for bar setup, limits and examples.
- **Styles:** [Graphite](themes/graphite.lua) is the default look. Try
  [Tide](themes/tide.lua), [Ember](themes/ember.lua), or the
  [Kiln and Meniscus presets](docs/style-presets.md) without replacing your config:

  ```sh
  env -u WAYLAND_SOCKET RIFT_STYLE="$PWD/themes/kiln.lua" ./build/rift
  ```

  For your own style, start with [style.lua](themes/style.lua). See
  [shell styling and icon lookup](docs/eidos.md),
  [window motion](docs/window-motion.md) and [GLSL effects](docs/glsl-effects.md).

## Scope

Nested Wayland only. Rift doesn't run a native DRM/KMS session, act as a display
manager, lock your desktop, or run X11 apps through XWayland. The panel isn't a
StatusNotifierItem/AppIndicator tray. GLSL can add transparent overlays to
tiles during window events; it doesn't sample app pixels or blur a backdrop.

[Roadmap](docs/roadmap.md) · [Keyboard and focus](docs/seat.md) ·
[Pointer behavior](docs/pointer.md) · [XDG lifecycle](docs/xdg-lifecycle.md)

[Floating windows and per-app rules](docs/floating.md)
