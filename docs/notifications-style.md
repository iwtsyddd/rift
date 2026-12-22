# Notification theme API

The optional `notifications` table in `style.lua` controls Eidos notification
cards. Existing themes that specify only width, margin, visible, anchor,
background or foreground remain valid. Fields omitted from the table inherit
defaults. Reload your theme normally (Super+R); invalid values reject the
entire new style and retain the previous one.

```lua
notifications = {
  width = 400, margin = 12, visible = 3, gap = 6,
  anchor = 'end', edge = 'top', order = 'newest',
  low_ms = 2500, normal_ms = 5000, critical_ms = 0,
  appearance = {
    background = '#20242d', foreground = '#eff3ff',
    padding = 12, radius = 12,
    border_width = 1, border = '#526177',
    accent_width = 3, accent = '#8eaef0', accent_side = 'start',
    show_app = true, show_icon = true, icon_size = 32,
    icon_side = 'start', icon_fallback = true,
    body_lines = 3,
    title = { font = 'Sans Bold', font_size = 16, align = 'start' },
    app = { font_size = 11, color = '#b7c3d6' },
    body = { font_size = 13 },
    show_close = true, close_glyph = '×', close_color = '#eeeeee',
    actions = { font_size = 13, color = '#eff3ff', background = '#343e52',
                radius = 6, height = 28, gap = 4, align = 'center' },
  },
  low = { accent = '#91b5a2' },
  critical = { accent = '#f16b6b', border = '#f16b6b', accent_width = 5,
               title = { color = '#ffd8d8' } },
  enter = { duration_ms = 160, offset_x = 18, offset_y = 0,
            alpha_from = 0, alpha_to = 1, ease = 'out-cubic' },
  exit = { duration_ms = 100, offset_x = 18, alpha_from = 1,
           alpha_to = 0, ease = 'in-out' },
}
```

## Stack placement and timing

| Field | Values | Default |
| --- | --- | --- |
| width | 120–720 px | 340 |
| margin | 0–64 px | 10 |
| visible | 1–5 cards | 3 |
| gap | 0–32 px | 0 |
| anchor | start / center / end | end |
| edge | panel / top / bottom | panel |
| order | newest / oldest (nearest the edge) | newest |
| background, foreground | #RRGGBB or #RRGGBBAA | shell colors |
| low_ms, normal_ms, critical_ms | 0–3600000 ms | 5000 / 5000 / 0 |

An explicit top or bottom edge is independent of panel location. If panel
and notifications share that edge, the notifications leave room for the panel.
Timing fields govern the server's default timeout; explicit application
timeouts retain their meaning. A zero timeout means persistent, not immediate
dismissal. D-Bus requests do not execute Lua.

## Per-notification appearance

Set any of these fields under `appearance`, then override individual
properties under `low`, `normal` or `critical`. Overrides are resolved per
field (including nested text fields). Other settings continue to inherit from
`appearance`, the top-level notification colors and the existing panel style.

| Field | Values |
| --- | --- |
| background, foreground, border, accent, close_color | #RRGGBB or #RRGGBBAA |
| padding | 0–40 px (default panel padding clamped to 4–16) |
| radius | 0–64 px (default panel radius) |
| border_width | 0–8 px (default 1) |
| accent_width | 0–16 px (default 0, no stripe) |
| accent_side, icon_side | start / end |
| body_lines | 1–5 (default 1) |
| icon_size | 8–96 px (default 32) |
| show_app | boolean (default false) |
| show_icon | boolean (default true) |
| icon_fallback | boolean (default false) |
| show_close | boolean (default true) |
| close_glyph | nonempty single-line UTF-8, max 24 bytes (default ×) |

Text tables `title`, `body`, `app`, and `actions` accept `font`
(a single-line Pango description, max 96 bytes), `font_size` (8–48 px),
`color` and `align` (start / center / end). The default font and size
come from the panel, and the default action color is the active-border color.
Body text is bounded plain text; no application-delivered markup or code is
evaluated. Icons are shown only when supported and available, or if the
configured fallback is enabled.

The actions table also accepts a `background` color, `radius` (0–40 px),
`gap` (0–24 px) and `height` (12–80 px). Action labels are aligned within
their clickable cells. The renderer constrains all geometry to the available
output and notification stack bounds.

## Decorative layers

The optional `layers` array under `appearance`, `low`, `normal` or
`critical` contains 0–8 declarative paint-only backplates. Layers paint in
array order behind the text, icons and buttons, clipped to the card's rounded
shape. They cannot change click targets or reserve layout space. Per-urgency
layers replace the whole inherited array; an empty array clears it.

```lua
appearance = {
  layers = {
    { width = 64, height = 0, align = 'end', x = -6,
      radius = 16, fill = '#aabbcc22' },
    { width = 24, height = 8, align = 'center', valign = 'end',
      y = -4, radius = 4, fill = '#ffccaa88' },
  },
},
critical = { layers = {} },
```

Fields: `width` 0–720 and `height` 0–1024 px (0 stretches to the card
dimension); `x` -720 to 720 px, `y` -1024 to 1024 px; `radius` 0–96 px;
`fill` #RRGGBB or #RRGGBBAA (transparent by default); `align` / `valign`
start / center / end (center by default). Offsets apply after alignment.
No Lua runs in the paint path.

## Animation

`enter` and `exit` accept `duration_ms` (0–1000), `offset_x` / `offset_y`
(-256 to 256 px), `alpha_from` / `alpha_to` (0–1) and `ease`
(linear / out-cubic / in-out). The default duration is zero (instant).
Entry alpha defaults to 0→1 and exit alpha to 1→0. Offsets default to zero.
Use small offsets and durations for responsive click targets.
