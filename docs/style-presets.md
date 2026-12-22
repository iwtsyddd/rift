# Eidos presets

These are optional styles for the nested compositor. They don't install
anything, change your desktop, or style applications' own widgets.

| | Kiln · warm Material | Meniscus · liquid glass |
|---|---|---|
| Controls | Cream command card under a sand-colored top bar; terracotta selection and cocoa text | A floating blue-black command card above a bottom strip; mint selection and a pale glass rim |
| Open / close | 228 ms soft landing / 126 ms departure | 325 ms rise and tiny overshoot / 176 ms fall |
| Feedback | Press-and-release focus, warm arc on the tile's upper lip | Buoyant focus and two glints traveling along the tile edges |
| At rest | Flat, opaque surfaces; no animated layer on app content | Translucent shell and input field; no animated layer on app content |

## Try one without installing it

From the repository on a Wayland desktop, choose **one**:

```sh
RIFT_STYLE="$PWD/themes/kiln.lua" ./build/rift
# or
RIFT_STYLE="$PWD/themes/meniscus.lua" ./build/rift
```

Open the launcher with **Mod+Space**. Use **↑/↓** to change the selection and
**Esc** to dismiss it. Open a second window and focus the first to see the
different motion signatures. **Mod+R** rereads the same style and its sibling
effect. Mod is Super by default; your bindings may differ.

For an editable copy, keep the same relative structure
(`kiln.lua` beside `effects/kiln.frag`, or `meniscus.lua` beside
`effects/meniscus.frag`) and point `RIFT_STYLE` at its absolute path. There
is no need to overwrite an existing style. Both expose `reduced_motion` at
the top of the file: set it to `true` for instant window/launcher transitions
without optical accents. In Meniscus, `opaque_controls=true` also replaces
the translucent fills with solids. These are explicit local options, not
automatic integration with OS accessibility preferences.

## What the glass does

Eidos blends the launcher's actual alpha over the tiled windows; blue and red
content behind it will show different tints. The panel reserves its own strip
so it does not place client content beneath itself. The GLSL runs on tiled
**window edges**, not on the launcher: it generates cached light accents
during motion. It never samples apps, blurs a backdrop, refracts text or
follows the pointer. Neither theme tints window centers at rest. Close
snapshots, fullscreen and maximized surfaces do not get these effects.

Every palette, curve and shader shipped here lives in the two [Lua
presets](../themes) and their [GLSL snippets](../themes/effects). See
[window motion](window-motion.md) and [the effect ABI](glsl-effects.md) for
limits and customization.

## Rosewood · warm charcoal

[Rosewood](../themes/rosewood.lua) pairs dark wine surfaces with a peach
accent, compact rounded controls, and a right-aligned notification stack. Its
notification cards use themed application icons, a small source label, a
short severity stripe, and pill-shaped action buttons. Critical notifications
have a warmer surface and a brighter outline. No image or effect is required.

For nested notification previews on a separate D-Bus session:

```sh
dbus-run-session -- env RIFT_EIDOS_BUS=1 RIFT_STYLE="$PWD/themes/rosewood.lua" ./build/rift
```

Launch your applications (or a notification test client) inside that session.
Use `reduced_motion = true` for instant notification, launcher and window
transitions. See [notification style](notifications-style.md) for all fields.
