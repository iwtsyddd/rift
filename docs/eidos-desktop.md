# Eidos tray and notifications

Native Rift enables desktop integration on the current session D-Bus when
`DBUS_SESSION_BUS_ADDRESS` is available. It does not start a bus or connect to
the system bus. For a separate VT while Hyprland is still running, start **a
new session bus**, then launch your apps from Rift:

```sh
dbus-run-session -- rift --native
# Personal ~/rift/try wrapper already selects native mode:
dbus-run-session -- ~/rift/try
# From the repository with its private dependencies / built binary:
dbus-run-session -- env LD_LIBRARY_PATH="$PWD/.deps/wlroots/usr/lib" "$PWD/.deps/build/rift" --native
```

Nested Rift defaults to **no** desktop bus integration: it won't touch the
host's tray or claim host notifications. To opt in on an isolated bus use
`dbus-run-session -- env RIFT_EIDOS_BUS=1 rift`. `RIFT_EIDOS_BUS=0` disables
integration in native mode too. Without a usable session bus, other compositor
functions still work. An already-running single-instance app stays on its
original bus; portals, DND providers and service activation may work differently
on a separate bus. Nothing installs, stops or replaces a host service.
If that bus disconnects, Eidos clears its old tray icons, menus and notifications
immediately. It retries the supplied bus address with an increasing delay (up to
eight seconds), restoring services without replacing an existing owner. Apps
must reconnect/register their own icons again; old notification actions are never
replayed on a new bus.

**Tray:** KDE StatusNotifierItem/AppIndicator icons sit before the right-hand status widgets.
Rift provides a watcher if there isn't one, otherwise it registers as a host.
Left click requests Activate, right click requests ContextMenu; Eidos renders top-level actions from an exported DBusMenu when available. Nested submenus are not supported. Application-provided DBusMenu separators
are drawn between visible rows. Hovering an enabled row highlights it, while
separators and disabled rows never send actions. Optional Lua theme fields:

```lua
tray_menu = {
  hover = "#49302d", separator = "#6b4943", disabled = "#c5a6a2",
  row_radius = 7, inset = 4, separator_height = 9, separator_width = 1,
},
```

Omit colors to inherit the active palette. Dimensions are in pixels.
Set separator_width to zero to leave a gap without drawing a line. Without that interface the app must implement ContextMenu itself.
Legacy XEmbed is not supported. Passive items are hidden. Waking and repainting
are driven by bus events; there is no per-frame item scan.

**Notifications:** applications using org.freedesktop.Notifications get plain-text
nonmodal cards. Click the card for its default action or to dismiss; × and right click
always dismiss. Labeled action buttons send ActionInvoked. Explicit timeout 0
persists; the normal default is five seconds and the critical default is persistent.
Up to 16 entries / four actions per entry. Replacement and programmatic close require
the same D-Bus sender. No history, sound or HTML/markup. Bounded app icons and validated raw image hints are supported; see [icon sources](notice-icons.md). If another
daemon owns the name, that daemon keeps it and Eidos won't show duplicate toasts.

Add to the table returned by `style.lua` and reload with your usual binding:

```lua
notifications = {
  width = 340, margin = 10, visible = 3, anchor = "end",
  -- Optional: otherwise use panel colors, type and corner radius.
  -- background = "#171a21", foreground = "#e9edf2",
},
```

See [the full notification style API](notifications-style.md) and [the Rosewood preset](../themes/rosewood.lua) for app icons, urgency overrides, colored layers, typography and transitions.

Cards grow inward from the selected edge. Horizontal anchor accepts start, center or end.
