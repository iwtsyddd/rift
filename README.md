# Rift

Rift is a C++20 Wayland compositor with a nested wlroots backend. Native clients
tile in opening order. Hover to focus or use Super+J/K to cycle, Super+Enter or Super+T to
open a terminal, and Super+Q to ask the focused window to close. When the host
uses Super, start Rift with `RIFT_MOD=alt`. No host settings need to change.

[Build and run](docs/nested-smoke.md) · [Keyboard and focus](docs/seat.md) ·
[Pointer behavior](docs/pointer.md) · [XDG lifecycle](docs/xdg-lifecycle.md)

## Eidos

The built-in strip shows **Rift** and the number of mapped windows. It draws no
window titles or buttons. By default it sits at the top and takes 28 logical
pixels. [Graphite](themes/graphite.lua) is the default look;
[Tide](themes/tide.lua) uses a taller blue strip at the bottom.

### Styling the shell

Start with [the annotated style sheet](themes/style.lua) or
[Ember](themes/ember.lua), a warm bottom strip with a rounded launcher that
fades in near the top. To preview either without changing your config, run
`RIFT_STYLE="$PWD/themes/ember.lua" /path/to/rift` from the checkout.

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
keyboard-modal even in its transparent corners. For reduced motion set all
three duration fields to zero. Values, ranges and defaults are in the example.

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
coordinates follow the currently drawn tile. When tiles cross in a
transition, their normal stacking order determines what you see and click.
Load **only local themes you trust**. The loader accepts an
owner-controlled regular file (not a symlink); it opens no Lua libraries and
limits file size to 16 KiB, Lua memory to 512 KiB and VM work to 50k
instructions. These in-process limits are not isolation for untrusted code.
The panel needs PangoCairo and a Lua 5.4/5.5 development package. Lua 5.5.1
was exercised locally; 5.4 has not been runtime-tested here.

### App search and shortcuts

Press **Mod+Space** inside Rift to open the Eidos app launcher. Type a
name or keyword, use **↑/↓** to select, **Enter** to launch, or **Esc** to
return to the same window. Underlying clients receive no clicks or typed
search input while the launcher is open. Mod is Super by default or Alt
when launched with `RIFT_MOD=alt`. If your host takes the shortcut, assign
another key (for example `launcher = Mod+F8`).

Copy [keys.conf](config/keys.conf) to `$XDG_CONFIG_HOME/rift/keys.conf`
(or `~/.config/rift/keys.conf`). Built-ins use `Mod+<XKB key name>`; add `Ctrl+`
or `Shift+` for an exact modified chord. Unlisted actions keep their defaults.
Set `focus_follows_mouse = false` for click-only focus, or
`terminal_command = foot --title "Rift terminal"` to choose a terminal.
Bind your own commands with e.g. `exec Mod+Shift+b = firefox --private-window`.
Commands use literal executable arguments, not a shell.
Run `rift --list-bindings` to print the bindings a new Rift process will load
(no Wayland session needed). Each action accepts up to eight comma-separated
alternatives, e.g. `next = Mod+j, Mod+Right`, or `none` to disable it.
By default **Mod+Q** requests close, **Mod+M** maximizes with the panel visible,
and **Mod+F** covers the whole output. [Seat and window modes](docs/seat.md)
lists the full defaults. Inside search the fixed editing controls are text,
Backspace, ↑/↓, Enter (including keypad Enter), and Esc.
Press the current **Mod+R** (or your configured reload shortcut) to reload
bindings and the Lua theme. A conflicting or malformed file leaves
bindings unchanged. Changing the base modifier itself requires restarting
Rift; the `RIFT_MOD` environment variable takes priority.

Start a query with **=** for a calculator (for instance `=(2 + 3) * -4`). Bare arithmetic like `3/2` works too. Results update as you type; division by zero shows an explanation and leaves the clipboard intact. Start with **:** to browse the offline emoji list, or search a name or keyword such as `:wave` or `:привет`. In either mode **Enter** copies the selected value to **Rift’s clipboard** and returns focus to the previous client. Paste there as usual; nothing is typed for you and the host clipboard is untouched. **Esc** cancels without copying.

The launcher rereads installed [desktop entries](https://specifications.freedesktop.org/desktop-entry/latest-single/) when you open it. ↑/↓ scroll through **all matches**, not just the visible rows. Names, generic names, executable names, desktop IDs and keywords are searchable. It checks `$XDG_DATA_HOME/applications`, application directories in `$XDG_DATA_DIRS`, and the default user and system [Flatpak exports](https://docs.flatpak.org/en/latest/conventions.html). A higher-priority desktop ID masks lower copies. Hidden, NoDisplay, missing TryExec and desktop-specific exclusions are respected for Rift. Binaries without a desktop file aren't indexed.

Entries must belong to root or the current user and not be group/other writable. System catalog directories must be root-owned; user catalog directories are also allowed in trusted user data locations. Links must resolve inside the catalog or its Flatpak deployment. A changed entry must be reopened before launch. The catalog scan stops at 4096 apps / 32768 directory entries, depth 8, 128 KiB per desktop file.

GIO expands the installed entry's `Exec` directly; search text never becomes a shell command. D-Bus entries need a usable `Exec` fallback. Terminal entries need Wayland foot or kitty in `/usr/bin`; these two fallback modes skip entries requiring the original `%k` filename. Rift supplies its own Wayland display and does not provide XWayland. Being listed does not guarantee a window: X11-only apps can't map one and some single-instance apps may forward to a running instance.

Icons are **off by default**. Set `launcher = { show_icons = true }` in `style.lua` and press Mod+R. Only visible application rows look up icons. Eidos checks trusted local hicolor directories (including HiDPI and scalable icons) and pixmaps, then a short list of Breeze and Adwaita fallbacks. PNGs are limited to 512 KiB and 1024×1024. With librsvg 2.52+ and libxml2 available at build time, Eidos can also render a passive SVG subset: at most 96 KiB, 512 active elements and 24 levels. It rejects external resources, DTDs, filters and embedded images. All thumbnails render at 32×32; up to 128 are cached. Missing or unsupported artwork gets a small grid in the theme's text color. No downloads or image previews.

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
