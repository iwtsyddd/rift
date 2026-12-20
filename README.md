# Rift

Rift is a C++20 Wayland compositor with a nested wlroots backend. Native clients
tile in opening order. Click to focus or use Super+J/K to cycle, Super+Enter to
open a terminal, and Super+Q to ask the focused window to close. When the host
uses Super, start Rift with `RIFT_MOD=alt`. No host settings need to change.

[Build and run](docs/nested-smoke.md) · [Keyboard and focus](docs/seat.md) ·
[Pointer behavior](docs/pointer.md) · [XDG lifecycle](docs/xdg-lifecycle.md)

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
