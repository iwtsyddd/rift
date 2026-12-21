# Floating windows

Press **Mod+V** to take the focused window out of the tiled layout. Hold **Mod**
and drag the floating window with the **left button** to move it. To resize, hover any edge or
corner until the resize cursor appears, then drag with the **left button**
without a modifier. Release to finish. Clicks and drags inside the window
still go to the app, and a fixed-size dimension stays fixed. The modifier (Super by default) and
`toggle_floating = Mod+v` are configurable in `keys.conf`.

First float centers real client geometry if it differed from the tile; when a
dimension came from the tile rather than the app, Rift uses two thirds of the
work area on that axis. Client size limits and panel bounds apply. A client
that has not yet drawn the new size is clipped rather than stretched.
Floating windows stay above the tiles; focusing a float raises it. Moving a
float does not resize its tiled neighbors. Toggling back returns it to its
tile. Its saved floating rectangle survives another toggle, workspace
switches and temporary maximize/fullscreen during the lifetime of that
toplevel. Exit exclusive mode before changing its floating state.

This is Rift policy, not a dependency on Hyprland. Compare its
[window rules](https://wiki.hypr.land/configuring/core/rules/window-rules/) and
[mouse bindings](https://wiki.hypr.land/configuring/core/binds/devices/mouse/).
## Float an application at launch

By default, windows start tiled. To start a particular application floating,
add a line to `${XDG_CONFIG_HOME:-$HOME/.config}/rift/keys.conf`:

```ini
float = Socksicle.desktop
```

Use the exact, case-sensitive Wayland app ID (letters, digits, dot, underscore
and hyphen), not the window title, executable name or a wildcard. Use one
line per app. Press **Mod+R** and restart the app; already mapped windows are
not changed. An app launched from a terminal follows the same rule as one
opened from the launcher. New matching windows start centered at their own
committed size, limited by the work area and app size constraints. An
initial maximize or fullscreen request still takes precedence.
