# Nested seat and keyboard commands

Click a visible client to give its owning window keyboard focus. A subsurface
or popup counts as a click on its toplevel. Hover only moves pointer focus.
An additional press during a drag never focuses the tile underneath it. In
an explicit XDG popup grab the wlroots seat routes keys and pointer events to
the grabbing client before any WM shortcut; an outside click dismisses the
grabbed popup without activating the window behind it.

| Keys | Action |
| --- | --- |
| Super+J / Super+K | Next / previous mapped window in opening order; wraps. |
| Super+Enter | Start a new kitty on this Rift instance's Wayland socket. |
| Super+R | Reload local Eidos theme and shortcut settings, retaining the last good settings on error. |
| Super+Space | Open the modal application search. |
| Super+Q | Send the active XDG toplevel a close request. The client decides whether to exit. |

A newly mapped window normally receives focus. When the active window goes
away its next mapped neighbor takes focus, wrapping if necessary. With no
windows there is no keyboard target. Changing focus does not move tiles.
When all minimum sizes won't fit, cycling switches the visible full-area tile.

Set `RIFT_MOD=alt` **on the Rift process** for Alt instead of Super if the host
intercepts Super. This does not change the host's shortcuts. Letters follow
the current XKB layout; extra Shift/Ctrl modifiers do not trigger commands.
A shortcut is handled once per press, not repeated. The selected modifier is
held back until an unbound key, mouse press or standalone tap needs it.
Explicit popup grabs retain their ordinary keyboard stream.

`RIFT_TERMINAL` can name a different installed native Wayland terminal executable
(e.g. `foot`). One executable, no shell command or argument parsing; don't use a
client for a server already running on the host. Rift sets `WAYLAND_DISPLAY`
only for the new process and drops inherited `WAYLAND_SOCKET` and `DISPLAY`.
To exit the compositor, close its outer window. There are no WM titlebars or
window buttons. Fullscreen, theme reload and game-style pointer locks are not
part of this step.

## Opt-in verification

Follow [the build guide](nested-smoke.md). This extends the private
[pointer integration test](pointer.md); additional local tools are kitty and
xkbcli. No test input is sent to the desktop socket. It opens a temporary
nested Hyprland window and disables forwarded mice only inside that private
parent before creating its virtual input devices.

```bash
timeout -k 3 65 python3 -Bu tests/pointer/smoke.py "$build_dir" --seat
RIFT_TEST_MOD=alt timeout -k 3 65 python3 -Bu tests/pointer/smoke.py "$build_dir" --seat
```

With a private wlroots prefix prepend `env LD_LIBRARY_PATH="$prefix/lib"`.
Three instrumented XDG clients distinguish next from previous, check exact raw
key streams/keyboard enter state and popup/subsurface ownership. Two real kitty
terminals record separate typed lines. Screenshots compare their tile bounds
across focus changes. A third real kitty is launched with the WM shortcut and
checks the child socket. This covers the nested keyboard/pointer path with
virtual input on its private parent, not physical hardware, DRM or multi-seat.
