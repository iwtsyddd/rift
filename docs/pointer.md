# Nested mouse (4.5)

Move over the visible pixels of a client to give that surface pointer focus.
Hold a button to drag: motion and button releases stay with the original surface
until the last pressed button is up. This works across tiles, subsurfaces and
popups. Leaving the outer window or losing the target clears the gesture. A
later physical button-up cannot become a stray release in a different client.
By default real pointer motion over client content also focuses its owning
window for typing, without moving the tiles. The launcher, quick settings and grabs block
hover activation. Set `focus_follows_mouse = false` to keep click-only focus;
see [keyboard and focus](seat.md).

The nested Wayland backend owns the output and cursor rendering. Rift also
listens to a wl_pointer on that **same** parent connection and event queue:
this supplies real enter/leave events and unclipped surface coordinates during
a drag. It does not open a device, inject input or grab the desktop. Hit testing
uses the visible scene and Wayland input regions, not the tile rectangle.
The focused client can set or hide its image or request a standard cursor shape;
on focus change Rift restores the default cursor.

If the parent offers relative-pointer-v1, Rift forwards its accelerated and
unaccelerated deltas with the original microsecond timestamp to the focused
client. It does not synthesize deltas from absolute position. **An implicit drag
is not an FPS-style pointer lock.** There is no independent escape mechanism
or verified parent-granted lock/confine lifecycle in this nested backend. Rift
therefore neither advertises pointer-constraints-v1 nor requests a host lock.
A game cannot count on continuous turning at the edge of the outer window.

## Opt-in integration test

Build as in [the nested smoke guide](nested-smoke.md). From a running Linux
Wayland desktop use Bash and point the test at that build. The test opens a
temporary Hyprland window on the desktop, then starts the real Rift executable
and all test clients inside it. All virtual pointer events and Hyprland control
commands target only the newly created private parent. Never substitute the
host socket. Locally installed prerequisites: Hyprland (Lua config), hyprctl,
dbus-run-session, grim, Python with Pillow, C compiler, pkg-config, Wayland
scanner, client libraries and wayland-protocols XML. No downloads or sudo.

```bash
timeout -k 3 55 python3 -u tests/pointer/smoke.py "$build_dir"
```

For a private wlroots prefix prepend `env LD_LIBRARY_PATH="$prefix/lib"` to
the command. Logs and cropped-by-scope parent screenshots stay in the printed
private tmp directory. The test checks two colored SHM clients, local motion,
multi-button drag, scroll, real relative motion, popup/subsurface hits and
input-region holes, cursor pixels/hide/reset, stale cursor requests, unmap and
client destruction during a drag, wrapper leave and normal close. It also checks
that no child constraints global is published. This is a scale-1 nested
single-seat/one-output test. It is not physical mouse, native DRM, pointer-lock,
touch, multi-seat or GPU hardware-cursor-plane verification.
