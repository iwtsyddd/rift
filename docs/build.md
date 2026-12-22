# Build and run

Follow the [build instructions](../README.md#build), then choose the
[native text-console session](native.md) or the [nested smoke test](nested-smoke.md). The terminal shortcut needs an installed native Wayland
terminal. Rift defaults to kitty; see [keyboard and focus](seat.md#custom-keys-and-commands)
to use another one.

## Dependencies

- C11 and C++20 compilers, CMake 3.20+, Ninja and pkg-config.
- wlroots 0.20.2 or newer in the 0.20 series (pkg-config module `wlroots-0.20`).
- Wayland server and client libraries (client 1.24+), Wayland protocols and
  `wayland-scanner`.
- Lua 5.4 or 5.5, PangoCairo, libsystemd (sd-bus), GIO (module `gio-unix-2.0`), Pixman and xkbcommon.

Optional: EGL and GLES2 enable [GLSL overlays](glsl-effects.md); librsvg 2.52+
and libxml2 enable SVG launcher icons. The `gbm` development module enables
Vulkan screenshot readback. Pixman screenshots need no extra module.

If your distro does not provide the required wlroots series, see the
[private-prefix build example](nested-smoke.md#1-build-on-the-desktop).
It uses an already extracted, compatible package without replacing system
libraries.

For direct launch from a Linux text console, wlroots must report
`have_drm_backend=true`, `have_libinput_backend=true` and `have_session=true`.
Install your distribution's development packages for libinput and libseat
(`libinput` and `seatd` on Arch); CMake reports whether support was built.
Use `-DRIFT_ENABLE_NATIVE=OFF` for a deliberately nested-only build. No
additional seat daemon is needed when your distro already uses logind.

## Optional Eidos features

The calculator, emoji picker, and Python widget adapter support are built by
default. Disable any of them independently at CMake configure time:

```sh
cmake -S . -B build -DRIFT_ENABLE_CALCULATOR=OFF -DRIFT_ENABLE_EMOJI=OFF -DRIFT_ENABLE_PYTHON_WIDGETS=OFF
```

With a launcher tool disabled, its prefix is treated as normal app search and
its shortcut hint is hidden. Existing widget configs still load with Python
support disabled: Python entries display their fallback text instead of
executing. When Python support is built, adapters still require an explicit
[opt-in at launch](widgets.md#trusted-python-adapter-optional).

## Renderers

Pixman is the default software renderer. Set `renderer = vulkan` in
[`rift.conf`](config.md) to make Vulkan the default for your Rift launches, or
try the wlroots Vulkan renderer for one launch:

```sh
env -u WAYLAND_SOCKET RIFT_RENDERER=vulkan ./build/rift
```

Vulkan needs a Vulkan-enabled wlroots build, access to a compatible GPU render node. In nested mode, the parent compositor
also needs compatible DMA-BUF formats. An explicit Vulkan
request fails instead of falling back to Pixman. Use the
[nested smoke test](nested-smoke.md#optional-vulkan-renderer) to verify client
presentation, not just renderer startup.

### Scroll timing

For one run set `RIFT_SCROLL_STATS=1` before your normal Rift launch (including
`--native`). On exit stderr reports logical scroll frames and bursts, intervals
between actual output presentations, and wall time in the renderer/commit path.
The last two include the sample count, mean, approximate p95 (1 ms buckets)
and worst sample. Discarded presentations are counted separately.

Only intervals during scroll activity (through 200 ms after the last input
frame) are included. A sparse wheel or a client that doesn't draw can produce
few or no samples. Presentation gaps are **not** missed-frame counts. Work
time includes driver waits: it is neither GPU time nor process CPU usage.
No input values, device IDs, window names or typed text are recorded; no
per-event output is written and no timer runs in the background.

## Check the build

```sh
./build/rift --version
./build/rift --list-bindings
ctest --test-dir build --output-on-failure
```

The [nested smoke test](nested-smoke.md) covers live client behavior that a
build and unit tests cannot. It also shows how to connect a client directly
to Rift's socket without changing the host session environment.

## Current limits

Rift manages one output. The [native backend](native.md) is experimental;
its hardware validation is limited to the configurations listed there. Rift
does not provide a display manager, session locking or XWayland. Eidos offers
session-bus tray and notification integration as described in the
[desktop integration guide](eidos-desktop.md); legacy XEmbed tray icons are
not supported. Optional GLSL overlays draw on top of tiles; they do not sample
client pixels or perform backdrop blur.
