# Runtime configuration and UI language

Create `${XDG_CONFIG_HOME:-$HOME/.config}/rift/rift.conf` (see the
[example](../config/rift.conf)) and restart Rift:

```ini
renderer = pixman
locale = ru
```

- **Renderer:** `pixman` (default software renderer) or `vulkan` (requires a
  compatible GPU and buffer formats). A nonempty `RIFT_RENDERER` overrides
  the file for that launch. A renderer does not select a seat backend.
- **Locale:** `en` (default), `ru`, or a custom language tag. This affects the
  launcher placeholder, prompts, footer and launch/copy errors, plus Quick
  settings headings and navigation/empty-state labels. App names, card labels
  and live values, calculator and emoji data, and diagnostics aren't translated
  by this setting. Labels explicitly set in `widgets.lua` are kept as written.
- **Keyboard layout:** independent of UI locale. Rift follows the parent
  Wayland compositor's XKB map and active group. Configure EN/RU layouts and
  the switch shortcut on the parent in nested mode. In [native mode](native.md)
  set `xkb_layout` and `xkb_options` here instead.
- **Qt Wayland decorations:** `qt_disable_window_decoration = true` opts into
  setting `QT_WAYLAND_DISABLE_WINDOWDECORATION=1` for newly launched applications
  through Rift hotkeys and the Eidos launcher. The default `false` preserves
  the inherited environment. Restart Rift to apply configuration changes. This
  does not alter the compositor environment, already-running clients, or
  decorations of non-Qt applications. Clients must honor the Qt variable;
  D-Bus-activated or pre-existing application instances may not receive it.

Existing `keys.conf`, `style.lua` and `widgets.lua` stay separate and unchanged.
An invalid runtime config is reported in the log and leaves Rift on its
defaults. An invalid or missing custom dictionary falls back to English
without resetting the renderer.

## Add a language

Set `locale = my-language` and place `locales/my-language.conf` under the same
config directory. A tag is 1–24 lowercase ASCII letters or numbers, plus
`-` and `_` after the first character. Dictionaries are plain UTF-8
`key = text` files, not scripts. Use `#` for full-line comments. Missing entries
use English; supplied entries must be nonempty and at most 240 bytes. Use the
[complete template](../config/locales/example.conf) to find every key.

Both files must be regular files owned by you and not writable by other users,
up to 16 KiB. Duplicate or unknown keys and malformed entries are rejected.
Do not add quotes or escapes around text. Built-in `en` and `ru` can't be
overridden; use another tag for a variation.
