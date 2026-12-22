# Eidos shell

Eidos provides the app launcher and status panel inside Rift. Press
**Mod+Space** to search installed apps. The panel includes a workspace strip,
[status widgets](widgets.md), [tray and notification cards](eidos-desktop.md) and [quick settings](quick-settings.md).

## Styling the shell

Rift defaults to [Graphite](../themes/graphite.lua). Start a custom style
with the [annotated style sheet](../themes/style.lua), or browse the
[style presets](style-presets.md). To preview [Ember](../themes/ember.lua)
without changing your config, run
`env -u WAYLAND_SOCKET RIFT_STYLE="$PWD/themes/ember.lua" ./build/rift` from the checkout.

Copy your choice to `~/.config/rift/style.lua` (or `$XDG_CONFIG_HOME/rift/style.lua`).
Edit it and press **Mod+R** inside Rift, including while searching. No client
restart is needed. A bad style keeps the last good one. Priority: explicit
`RIFT_STYLE`, explicit `RIFT_THEME`, then `style.lua`; when that file is absent,
Rift still reads the original `theme.lua`. Existing flat themes remain valid.

The style sheet is a restricted Lua table, not a second language. Named
locals act like palette or spacing tokens. The `panel` and `launcher` tables
group typography, spacing, placement, corners and colors by component. Use
`placeholder`, `input_text`, `selected_bg`, `selected_text` and `error` to style
launcher states. `background` and `foreground` in the launcher inherit the
root colors when omitted. Set `launcher.duration_ms` and `launcher.ease` for
a texture fade without animating the input region. The launcher stays
keyboard-modal even in its transparent corners. For reduced motion set the launcher duration to zero and use
`animations={open="none",close="none",retile="none",focus="none"}`. Values, ranges and defaults are in the example.

The same table controls tile appearance:

| Theme key | Default | Meaning |
| --- | --- | --- |
| `border_width` | `2` | Inside rounded outline in logical pixels (0–8; 0 hides it) |
| `border_active` | `"#87abd6"` | Focused tile outline |
| `border_inactive` | `"#393f4a"` | Other tile outlines |
| `open_mode` | `"fade-scale"` | `"fade"` for only the original fade; `"scale"` for center zoom without fade |
| `open_duration_ms` | `140` | Opening transition in milliseconds (0–1000; 0 disables it) |
| `layout_duration_ms` | `180` | Reflow on map/unmap in milliseconds (0–1000; 0 disables it) |

Both outline colors also accept `#RRGGBBAA`. Mod+R repaints existing outlines.
Opening options are captured at map time; focus, output resize and reload
do not replay the effect. Tiles animate between layout positions when other
tiles map or unmap. Clients are configured for the final size only; pointer
coordinates follow the drawn content, not unpainted space during a resize. When tiles cross in a
transition, their normal stacking order determines what you see and click.
Load **only local themes you trust**. The loader accepts an
owner-controlled regular file (not a symlink); it opens no Lua libraries and
limits file size to 16 KiB, Lua memory to 512 KiB and VM work to 50k
instructions. These in-process limits are not isolation for untrusted code.
See [window motion](window-motion.md) for all four animation events.

## Wallpaper

In the root of `~/.config/rift/style.lua`, add a local PNG and press **Mod+R**:

```lua
return {
    wallpaper = { path = "wallpapers/ridge.png", color = "#141a26", quality = "original" },
}
```

If you already have a style table, add only the `wallpaper = ...` line to
that table. Paths are absolute or relative to the selected style file
(there is no shell or `~` expansion). The image fills Rift's output with a
center crop and does not stretch. The color shows through PNG transparency.
Use just `wallpaper = { color = "#141a26" }` for a solid or omit the table for
black. This does not change `background` (the panel color) or the host's
desktop. Fullscreen keeps its black letterbox and no panel; maximized windows
still keep the panel.

Use a trusted regular PNG you own (not group/world writable or a final
symlink). Limits: 16 MiB encoded, 4096 px per side, 8,847,360 pixels total
(enough for 4096×2160); no additional build dependencies.

| `wallpaper.quality` | Texture stored by Rift |
| --- | --- |
| `"original"` (default) | Full source resolution, exactly as before. Omit the key or use this value for the sharpest image. |
| `"economy"` | Fit the wallpaper texture within 1920×1080 (1080×1920 for portrait). It downsamples once without stretching, cropping or upscaling the source. Square images are capped at 1080×1080. Fine details can look softer, especially on a 4K monitor. |

For a 3840×2160 PNG, economy stores 1920×1080 pixels: roughly 7.9 MiB
instead of 31.6 MiB raw at four bytes per pixel, before driver overhead.
This limit applies to the texture; the usual centered cover on output is unchanged.
This is downsampling, not PNG recompression or a GPU block-compression
format. It never writes to the original file. The panel, text, windows,
screenshots and output resolution are not downsampled. Both modes initially
decode the full image; a lower startup peak is not guaranteed.

Rift reads and uploads the image at startup and when Mod+R sees a changed
file, backdrop color or quality. Other reloads only check the file identity.
Both renderers recrop the stored texture on resize without reopening or
decoding the file. Set `quality = "original"` and press Mod+R to load the
full-resolution source again.
A bad or missing image rejects the whole style change and keeps the previous
theme. If the style also changes a GLSL effect, the panel and wallpaper wait
for that shader to compile successfully. At startup, a rejected style leaves
the black default. No URL, slideshow or background watcher.

## Workspace strip

The panel shows the current workspace and workspaces with mapped windows.
The numbers are their real IDs, with a thin underline for the current one
even when it is empty. Click a number to switch to that exact workspace.
On wide panels the exact current window count appears beside the strip.
The status widgets still open quick settings.

On narrow panels the brand and count give way first. If not all occupied
workspaces fit, the strip keeps those nearest to the current workspace in
the visible list. At a single slot it shows just the current number.
Mod+1 through Mod+9 still reach every workspace, even if it is hidden in
the panel. Fullscreen hides the strip; maximize keeps it.

`panel.desk_accent` sets the underline color (default: panel foreground).
`panel.desk_radius` controls the rounding of the underline ends.
`panel.desk_marks = true` adds up to three small window dots beneath occupied
inactive workspaces; they are off by default. Typography, alignment and inset
still follow the other `panel` keys. Mod+R reloads these settings without
moving focus.

Set `panel.focus_header = true` to replace the default brand and window count
with the selected window title at the leading edge and the workspace numbers
at the physical center. Empty titles use “Rift”. Long titles are clipped;
they are plain text and never logged. This layout overrides `panel.align`.
The title and adjacent widgets give way on narrow panels so the current desk
keeps its click target.

## Keyboard layout

When the host keyboard has more than one XKB layout, Eidos shows the active
one next to the status widgets: `en` for English, `ru` for Russian, or
`#1`, `#2`, etc. for other groups in the host keymap. The label is
read-only and independent of Rift's interface language. It disappears when
the wrapper loses keyboard focus or has no valid layout, and on narrow
panels it gives way to the existing desk strip and status widgets.

## Which apps and icons appear?

The launcher rereads installed [desktop entries](https://specifications.freedesktop.org/desktop-entry/latest-single/) when you open it. Catalog indexing runs off the compositor thread, so text entry and keyboard navigation stay responsive while the scan completes.

↑/↓ move through **all matches** and wrap at either end. Page Up / Page Down move by the number of visible rows without wrapping; Home / End jump to the first / last result. These keys work in the emoji list too. Editing the query selects the first new result. On a narrow output the input shows the newest characters rather than clipping what you just typed.

Names, generic names, executable names, desktop IDs and keywords are searchable. It checks `$XDG_DATA_HOME/applications`, application directories in `$XDG_DATA_DIRS`, and the default user and system [Flatpak exports](https://docs.flatpak.org/en/latest/conventions.html). A higher-priority desktop ID masks lower copies. Hidden, NoDisplay, missing TryExec and desktop-specific exclusions are respected for Rift. Binaries without a desktop file aren't indexed.

Entries must belong to root or the current user and not be group/other writable. System catalog directories must be root-owned; user catalog directories are also allowed in trusted user data locations. Links must resolve inside the catalog or its Flatpak deployment. A changed entry must be reopened before launch. The catalog scan stops at 4096 apps / 32768 directory entries, depth 8, 128 KiB per desktop file.

GIO expands the installed entry's `Exec` directly; search text never becomes a shell command. D-Bus entries need a usable `Exec` fallback. Terminal entries need Wayland foot or kitty in `/usr/bin`; these two fallback modes skip entries requiring the original `%k` filename. Rift supplies its own Wayland display and does not provide XWayland. Being listed does not guarantee a window: X11-only apps can't map one and some single-instance apps may forward to a running instance.

Apps started from the launcher and key-bound commands receive the active Rift
Wayland display. Native sessions also set `XDG_SESSION_TYPE=wayland`; nested
sessions preserve the parent's session type. Rift removes an inherited
`DISPLAY`, `WAYLAND_SOCKET` and stale activation/startup tokens so children do
not attach to the wrong display.

The [quick settings card](quick-settings.md) shares the launcher palette, font and fade but owns its own status rows and click targets.

Launcher app artwork is **off by default**. Set `launcher = { show_icons = true }` in `style.lua` and press Mod+R. Only visible application rows look up icons. Eidos checks trusted local hicolor directories (including HiDPI and scalable icons) and pixmaps, then a short list of Breeze and Adwaita fallbacks. PNGs are limited to 512 KiB and 1024×1024. With librsvg 2.52+ and libxml2 available at build time, Eidos can also render a passive SVG subset: at most 96 KiB, 512 active elements and 24 levels. It rejects external resources, DTDs, filters and embedded images. All thumbnails render at 32×32; up to 128 are cached. Missing or unsupported artwork gets a small grid in the theme's text color. No downloads or image previews.

## Tile appearance

Tiles leave 4 logical pixels around the work area and 10 between neighbors.
Their 16 px rounded clip applies to toplevel content and its subsurfaces, not
popups. Clicks in the cut corners or gaps do not hit the tile. On a tight
output, margins shrink before client minimums. A split can shift away from
the midpoint or turn through 90° to keep both clients visible. If neither
direction fits the chosen tile, only the focused client is shown. Changing
focus otherwise leaves the layout unchanged.

Rift negotiates server-side decorations but draws no titlebar, tabs or
buttons. UI painted as application content is left intact. The nested
Pixman backend uses integer-pixel contours at scale 1, not antialiased blur.

### Drawing on the bar

Use the `panel` table in `style.lua`. See [the floating bar example](../themes/floating-bar.lua).
`inset_x` (0–32) and `inset_y` (0–16) expose the wallpaper around the
bar without changing its reserved height or hit targets. `radius`, `stroke`
(color) and `stroke_width` (0–8) control its outer frame. Keep the insets small
enough for the font and use sufficient horizontal padding. `desk_underline=false`
hides the default marker when a badge is used; `active_ink` sets its text color.

`panel.layers` is a dense list of up to 32 shapes. Each shape paints **behind**
the contents of its anchor. A `bar` layer paints first; the available groups
then paint layers in list order at their own anchor. Nothing new is clickable.
No layers run Lua when painting and none schedule timers or frames.

| Field | Values |
| --- | --- |
| `anchor` | `bar` (default), `left`, `center`, `right` widget strip, `desks`, or `active` workspace cell. Empty groups don't paint. |
| `shape` | `rect` (default) or `ellipse`. Make a line with a 1px-wide or high rectangle. |
| `width`, `height` | Logical pixels (0–4096 / 0–80). Omit or set to 0 to use the anchor extent. |
| `align`, `x`, `y` | Horizontal `start`, `center` (default), or `end`; offset from that position by x (±2048) and from vertical center by y (±80). |
| `radius`, `fill` | Rectangle radius 0–80; fill defaults to transparent. |
| `stroke_width`, `stroke` | Inner ring 0–8px. Colors accept `#RRGGBB` or `#RRGGBBAA`. |

For instance `{anchor="bar",shape="ellipse",align="start",x=5,width=4,height=4,fill="#ffd0bf"}` adds a fixed dot.
Group shapes follow measured content (including an ellipsized track title) and clip to their slot
and the round frame. Workspace and widget actions still use their original hit regions.
This is decorative drawing, not a QML host or a shader callback.
