# Rift

Rift is a C++20 Wayland compositor with a nested wlroots backend. Native clients
tile in opening order. Click to focus or use Super+J/K to cycle, Super+Enter to
open a terminal, and Super+Q to ask the focused window to close. When the host
uses Super, start Rift with `RIFT_MOD=alt`. No host settings need to change.

[Build and run](docs/nested-smoke.md) · [Keyboard and focus](docs/seat.md) ·
[Pointer behavior](docs/pointer.md) · [XDG lifecycle](docs/xdg-lifecycle.md)

## Eidos

The built-in strip shows **Rift** and the number of mapped windows. It draws no
window titles or buttons. By default it sits at the top and takes 28 logical
pixels. [Graphite](themes/graphite.lua) is the default look;
[Tide](themes/tide.lua) uses a taller blue strip at the bottom.

To try Tide without touching your config, start the built executable with
`RIFT_THEME="$PWD/themes/tide.lua" /path/to/rift` from this checkout.
Normally Rift reads `$XDG_CONFIG_HOME/rift/theme.lua` (or
`~/.config/rift/theme.lua`). Put one example there, edit or replace it and
press **Super+R** inside Rift (**Alt+R** with `RIFT_MOD=alt`). The strip and
work area change together without restarting clients. A bad reload keeps the
last good style; a missing or bad initial theme uses the built-in default.

A theme returns one Lua table: `edge` (top/bottom), integer `height` (18–80)
and `background`/`foreground` (`#RRGGBB` or `#RRGGBBAA`). Omitted fields use
built-in defaults. Load **only local themes you trust**. The loader accepts an
owner-controlled regular file (not a symlink); it opens no Lua libraries and
limits file size to 16 KiB, Lua memory to 512 KiB and VM work to 50k
instructions. These in-process limits are not isolation for untrusted code.
The panel needs PangoCairo and a Lua 5.4/5.5 development package. Lua 5.5.1
was exercised locally; 5.4 has not been runtime-tested here.

Tiles leave 4 logical pixels around the work area and 10 between neighbors.
Their 16 px rounded clip applies to toplevel content and its subsurfaces, not
popups. Clicks in the cut corners or gaps do not hit the tile. On a tight
output, margins shrink before client minimums; focus changes keep the same
geometry unless the minimum-size fallback is active.

Rift negotiates server-side decorations but draws no titlebar, tabs or
buttons. UI painted as application content is left intact. The nested
Pixman backend uses integer-pixel contours at scale 1, not antialiased blur.
To run the real two-kitty screenshot/input test at the reference size:

```bash
RIFT_TEST_WIDE=1 python3 -Bu tests/pointer/smoke.py "$build_dir" --seat
```

With a private wlroots prefix prepend `env LD_LIBRARY_PATH="$prefix/lib"`.
The harness prints its private run directory; `rift-two-kitty.png` contains
only the Rift window, cropped from the test parent's display.
