# Notification icons and urgency

Eidos uses the supplied D-Bus image-data hint first, if valid, then the
app_icon theme name, then the desktop-entry hint (a desktop ID or its
.desktop filename). It reads only bounded trusted installed desktop files
and resolves their Icon basename using the same installed icon lookup as
the launcher. A safe application name is a final lower-case name lookup.
Absent or invalid icons use the theme's configured fallback.

The server advertises `icon-static` only, not animated or inline body images.

Client-supplied absolute paths, relative paths, URIs and icon image-path
hints are not opened. A desktop entry's Icon value must also be a safe
basename. Only trusted icon roots are used. Image data accepts 8-bit RGB
or RGBA with matching alpha/channel count, valid stride and dimensions
through 512×512, at most 1 MiB. It is converted to premultiplied Cairo
ARGB and fitted without stretching into a 64×64 surface. Theme icons use
the launcher’s passive bounded decode. The 32-entry positive/negative
cache and a limit on uncached lookups per second avoid unbounded disk
or memory use.

Urgency defaults to normal (1); low (0) and critical (2) select the
corresponding visual style and default timeout. Configured timeouts are
only applied to newly received or replaced notifications with negative
expire_timeout; an explicit timeout of zero still persists.
