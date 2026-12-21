# Floating windows

Press **Mod+V** to take the focused window out of the tiled layout. Hold **Mod**
and drag the floating window with the **left button** to move it or the **right
button** to resize its bottom-right corner. Release to finish. Ordinary clicks
and drags still go to the app. The modifier (Super by default) and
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
All windows start tiled. No Windows-style title bar, per-app float rules or
Hyprland config parser is implied.
