# Rift

Rift is a C++20 Wayland compositor with a nested wlroots backend. Native clients
tile in opening order. Click to focus or use Super+J/K to cycle, Super+Enter to
open a terminal, and Super+Q to ask the focused window to close. When the host
uses Super, start Rift with `RIFT_MOD=alt`. No host settings need to change.

[Build and run](docs/nested-smoke.md) · [Keyboard and focus](docs/seat.md) ·
[Pointer behavior](docs/pointer.md) · [XDG lifecycle](docs/xdg-lifecycle.md)
