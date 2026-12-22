# Nested XDG lifecycle (04)

Each toplevel owns its opening-order ID, live title/app ID, last layout tile
and its scene. Mapping the newest client activates it. Unmapping releases its
tile but keeps its ID; destroying its role drops the record. A vanished active
window hands the keyboard to the last remaining mapped window. No pointer
commands, panel, hotkeys or native backend are part of this step.

The first bufferless commit previews a layout without disturbing mapped
clients. The first buffer maps the window and applies the actual layout.
For an already mapped window, resize moves/clips its existing committed
content immediately. Its geometry origin can differ from its surface
origin. ACK does not submit content; the scene uses the wl_surface commit.
A popup scene is attached to its parent's geometry origin, independently
of the toplevel content clip. It is not a layout client.

## Tiled state and capabilities

Rift advertises xdg-shell version 5. Clients using version 2 or newer receive
all four tiled-edge states when constrained by the tiling grid; floating,
maximized and fullscreen windows clear them. This is a standard hint to
toolkits to omit shadows or other external decorations along those edges,
not an instruction to crop or remove a client's title bar. Version 1
clients keep their original maximize/fullscreen semantics without fake
maximize states.

Version 5 clients are told that maximize and fullscreen are supported.
Rift does not implement xdg-toplevel minimization or a compositor window
menu and does not advertise those capabilities. An app's own tray/hide
feature remains independent.

## Animated presentation

Clients receive the final layout size, not a series of intermediate
configures. While a client draws the new size, Rift
clips its last committed buffer without distorting it; newly exposed space
remains empty until painted. Only animation zoom scales client content. Popups remain
attached to their owner; the same transform is inverted for pointer
hit-testing and grab coordinates. See the [theme settings](window-motion.md)
for the opening modes and independent layout duration.

## Original local acceptance before animated presentation

Debug CMake/Ninja, wlroots 0.20.2, Pixman, scale 1, disposable nested
Hyprland. The two Wofi 1.5.3 instances used native normal-window mode on
the actual socket printed by Rift (see [nested smoke](nested-smoke.md)).
Both returned exactly `rift-key-42` and exited 0: first the newest client,
then the one that regained keyboard focus. Input was sent only to the
private parent via its verified virtual keyboard, not to the desktop.

A separate pair of native xdg-shell/SHM test clients made the timing visible:

| Step | Observed |
|---|---|
| A draws a full red buffer, then ACKs resizes without redrawing. Map B with a deliberately small green buffer. | A's 907×464 old buffer immediately clipped to 453×464. B occupied the right tile and drew 80×50. No red pixels leaked under the rest of B's tile. |
| Map B's 48×32 popup with parent-relative offset (10,8). Disconnect B without separately dismissing its popup. | Purple rectangle at (10,8) relative to B. B and menu disappeared. A regained the entire 907×464 even before attaching a new buffer. |
| Open a second resizable client and shrink the actual wrapper. | Wrapper 907×464 → 833×390. Actual committed client buffers 416×390 and 417×390. |
| Unmap and remap A without destroying its role. | The other client temporarily committed 833×390. A returned on the left and the other client on the right, matching original order. |
| Close wrapper normally. | Rift exit 0, child socket removed, original parent session remained available. |

These are nested protocol/pixel and keyboard checks, not DRM, physical input,
an interactive popup grab, or arbitrary seat focus commands. The separate
layout CTest also covers reserve and minimum-size fallback.
