# Nested seat and keyboard commands

Moving the mouse over visible client content gives its owning window keyboard
focus without a click. A subsurface or popup belongs to its toplevel. Crossing
a gap or the panel leaves the last window active. A stationary mouse never
undoes keyboard cycling, launcher dismissal, or new-window focus. Set
`focus_follows_mouse = false` in `keys.conf` and reload to use click-to-focus.
An additional press during a drag never focuses the tile underneath it. In
an explicit XDG popup grab the wlroots seat routes keys and pointer events to
the grabbing client before any WM shortcut; an outside click dismisses the
grabbed popup without activating the window behind it.

| Keys | Action |
| --- | --- |
| Super+J / Super+K | Next / previous mapped window in opening order; wraps. |
| Super+Enter / Super+T | Start the configured terminal (kitty by default) on this Rift instance's Wayland socket. |
| Super+R | Reload shortcut, style and widget settings. |
| Super+Space | Open the modal application search. |
| Super+S | Open [Eidos quick settings](quick-settings.md). |
| Super+M | Maximize the focused window below/above the visible panel. Press again to restore its previous geometry. |
| Super+V | Toggle [floating](floating.md). Mod+left drag moves it; plain left drag on an edge or corner resizes it. |
| Super+F | Toggle fullscreen on the active window inside the Rift output. |
| Super+Q | Send the active XDG toplevel a close request. The client decides whether to exit. |

Each workspace splits the next least-divided tile in opening order along its
longer side. On a typical landscape output two windows are side by side, the
third goes below the first and the fourth below the second. Opening a window
changes just one existing cell. Closing the newest restores the prior cells;
closing an older one re-tiles the remaining opening order. Floating windows
do not participate.

A newly mapped window normally receives focus. When the active window goes
away its next mapped neighbor takes focus, wrapping if necessary. With no
windows there is no keyboard target. Changing focus does not move tiles.
When all minimum sizes won't fit, cycling switches the visible full-area tile.

Maximize (`toggle_maximize`) fills the work area without gaps or border. It keeps
Eidos visible and leaves the panel outside the client's pointer region. A maximized
window can enter fullscreen with Mod+F and return to maximized with Mod+F again.
Mod+M in fullscreen goes straight to maximized. Cycling to another window or
closing the owner ends both modes. Background clients can request either mode
but cannot steal focus. A tiled app that remembers it was maximized (such as
Dolphin) restores that state on an empty workspace only; the next ordinary
tile brings both windows back into the layout. Maximizing an already open
window remains explicit and will not yield to new windows.

Fullscreen covers the nested output, not the host desktop. Rift hides its
panel and the other clients, removes gaps and outlines, and lets the client
receive clicks where the panel was. Apps can also request XDG fullscreen
before their first map or while focused. A new window does not take focus
from a fullscreen client. Use Mod+F again to restore the previous mode or cycle to a different window
with Mod+J / Mod+K to return to tiling. Closing or unmapping the fullscreen
client restores tiling and hands focus to its next mapped neighbor.

Set `RIFT_MOD=alt` **on the Rift process** for Alt instead of Super if the host
intercepts Super. This does not change the host's shortcuts. Rift uses the
parent Wayland keyboard's XKB map and active layout, including layout switches.
Text always uses the active layout. For Rift shortcuts, a binding in the active
layout wins; a different host layout can supply a Latin letter when the active
key has no match. Chords match exactly: for example `Mod+Ctrl+j` does
not match `Mod+j`. Caps Lock and Num Lock are ignored for modifier matching.
A shortcut is handled once per press, not repeated. The selected modifier is
held back until an unbound key, mouse press or standalone tap needs it.
Leaving the Rift window in the host clears nested keyboard focus and the held
shortcut state. Coming back does not replay keys that were pressed outside.
Explicit popup grabs retain their ordinary keyboard stream. The launcher
accepts only modal input and the configured reload chord; hover, terminal
shortcuts and custom commands cannot steal its focus.

## Key repeat

Hold a printable key, Space, Backspace or a navigation key to repeat it.
Each Wayland application handles repeats using Rift’s advertised rate and its
XKB keymap. Eidos uses the same timing for launcher text, deletion and list
navigation. Window shortcuts, modifiers, launch/activate and toggles fire
only once per press. Releasing the key or leaving an overlay stops its repeat.

In the table returned by `~/.config/rift/style.lua`:

```lua
keyboard = { repeat_rate = 25, repeat_delay_ms = 400 },
```

The rate is in repeats per second (0–200; 0 disables repeat). The initial
delay is in milliseconds (0–5000). Native devices on the same seat share both
values, including keyboards plugged in after a reload. Nested sessions use
the same policy independently of the outer compositor. Press Mod+R to reload
valid settings; invalid settings leave the running theme unchanged.


## Custom keys and commands

Copy [the example keys.conf](../config/keys.conf) to
`${XDG_CONFIG_HOME:-$HOME/.config}/rift/keys.conf` and edit the copy. For example:

```ini
focus_follows_mouse = true
terminal = Mod+Return, Mod+t, Mod+Shift+Return
terminal_command = foot --title "Rift terminal"
exec Mod+Ctrl+b = firefox --private-window
exec Mod+Shift+1 = kitty --title "Scratch pad"
```

All shortcuts include the configured base Mod; optional Ctrl and Shift can
appear in either order. For shifted symbols use the unshifted key name in
the current layout, e.g. `Mod+Shift+1`. The built-in action lines still accept
up to eight comma-separated alternatives or `none`. Every explicit chord
must be unique. For compatibility an older config explicitly binding Mod+t
to a different action keeps that mapping instead of the new terminal alias.

`exec` and `terminal_command` take a program followed by literal arguments.
Use quotes or backslash to group spaces. No shell is invoked implicitly:
no pipes, variable expansion, globbing, or command substitution. One
config supports up to 128 custom shortcuts and 64 words per command.
Use programs you trust. Commands start only when their shortcuts are pressed;
editing, listing or reloading a config does not execute them. An invalid
file leaves the previous bindings, commands and focus setting intact.

The startup environment variable `RIFT_TERMINAL` overrides `terminal_command`
with a single executable name (no argument parsing), as in previous versions.
Use an installed native Wayland terminal such as `foot`, not a client of an
already running host server. Rift passes the private `WAYLAND_DISPLAY` only
to the new process and drops inherited `WAYLAND_SOCKET`, `DISPLAY` and
startup activation tokens. Existing single-instance apps may reuse a window.
Run `rift --list-bindings` to print the effective config for a new process.

To exit the compositor, close its outer window. There are no WM titlebars or
window buttons. Game-style pointer lock and confinement are not implemented.

## Opt-in verification

Follow [the build guide](nested-smoke.md). This extends the private
[pointer integration test](pointer.md); additional local tools are kitty and
xkbcli. No test input is sent to the desktop socket. It opens a temporary
nested Hyprland window and disables forwarded mice only inside that private
parent before creating its virtual input devices.

```bash
timeout -k 3 150 python3 -Bu tests/pointer/smoke.py "$build_dir" --seat
RIFT_TEST_MOD=alt timeout -k 3 150 python3 -Bu tests/pointer/smoke.py "$build_dir" --seat
```

With a private wlroots prefix prepend `env LD_LIBRARY_PATH="$prefix/lib"`.
Three instrumented XDG clients distinguish next from previous, check exact raw
key streams/keyboard enter state and popup/subsurface ownership. Two real kitty
terminals record separate typed lines. Screenshots compare their tile bounds
across focus changes. A third real kitty is launched with the WM shortcut and
checks the child socket. This covers the nested keyboard/pointer path with
virtual input on its private parent, not physical hardware, DRM or multi-seat.

## Numbered workspaces

The nested output has nine workspaces. **Mod+1** through **Mod+9** select one.
**Mod+Shift+1** through **Mod+Shift+9** send only the focused window and stay on
the source workspace. Eidos shows the current number and its mapped window count.
Empty workspaces have no keyboard target. Cycling, pointer hits and focus follow
only the visible workspace. Switching is ignored during a held pointer button,
a client grab or an open launcher.

Each workspace remembers its focused window and its fullscreen/maximize state.
Sending a window leaves those modes and does not displace an existing destination
focus. Unmapping and remapping a window keeps its workspace. Popups belong to
their parent. This model is for a single nested output; it is not a host or native
session workspace manager.

Remap individual actions in `keys.conf`, e.g. `workspace_2 = Mod+F2` and
`send_to_workspace_2 = Mod+Shift+F2`, or assign `none`. Old explicit commands
and exec shortcuts take precedence over implicit workspace defaults. Two
explicit assignments to the same chord still fail the entire reload.

The opt-in `--seat` suite above exercises the workspace shortcuts against the
nested executable, including pixel visibility, keyboard routing, held buttons,
a real XDG popup grab, hidden remap/destruction and launcher modality.

## Screenshot to clipboard

Press **Print Screen** to copy the whole Rift output (including the panel,
overlays and pointer) as `image/png`. Paste it into an image-capable application
in the same session. In nested mode this does not capture the host desktop or
replace its clipboard; the host must pass the key to Rift. No image is saved.

Press **Ctrl+Shift+S** to freeze a snapshot of Rift. Drag the left mouse
button on that still image: even if a video changes underneath, the preview
and the copied pixels come from the moment you pressed the shortcut.
Applications keep running and the live desktop returns when selection ends.
Release to copy an `image/png` to Rift’s clipboard. Press Escape or click
without dragging to keep the previous clipboard. The surrounding screen dims;
the outline uses the active border RGB from `style.lua`. Neither the outline
nor the pointer is in the cropped PNG. Focus loss and output changes cancel
the selection. No screenshot is written to disk. When nested, the host must
pass the shortcut through; only clients inside Rift see this clipboard.
Region mapping currently supports only a normal, scale-1 output; other output
transforms and scales are not supported.

In `keys.conf`, `screenshot_region = Ctrl+Shift+s` is the default.
Set it to `Mod+F9` to rebind it or `none` to give the chord back to apps.

In `keys.conf` use `screenshot = Print` (default), a chord such as
`screenshot = Mod+F8`, or `screenshot = none`. One capture is processed at a
time (up to 16 megapixels). An unavailable capture or a newer selection leaves the clipboard alone.

Screenshot pixels are transient; the current PNG lives in a sealed anonymous
RAM-backed file, not a growing heap cache or a file in your home directory.
A replacement frees the old PNG unless an already accepted paste is still
reading it. Up to three transfers can finish asynchronously within five
seconds and a shared 96 MiB transfer budget. A stalled or disconnected
receiver cannot hold old screenshots indefinitely.

### Manipulating tiled windows

Hover the gap between two tiles for the horizontal or vertical resize cursor.
Drag it with the **left button only**. All clients on each side keep their
minimum sizes. To exchange tiles, hold the configured modifier (Super by
default), drag from inside one client to another with the left button and
release. Dropping on a gap, a floating window or outside Rift makes no change.
These gestures do not convert tiles into floating windows. Floating windows
retain their existing modifier-drag bindings.

While moving a tile with Mod+left, its live content follows the pointer at
native scale. The original slot stays reserved. The outline marks a valid
destination before release, even when the moved window partly covers it.
Release over the destination to exchange the two clients. Drop elsewhere,
press Escape or switch away from the session to restore the original tile.

For a private visual regression check, build the test parent from
[the soak guide](../tests/soak/README.md) and run
`python3 tests/soak/tile-drag.py PATH_TO_PARENT PATH_TO_RIFT`.
Add `--render-node /dev/dri/renderD128` to test Vulkan when available.
The test uses synthetic mouse input and captures only its disposable display.
