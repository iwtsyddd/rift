<div align="center">
  <img src="./icon.svg" width="72" height="72" alt="">
  <h1>Rift</h1>
  <p>A nested tiling Wayland compositor for Linux.</p>
  <p><a href="docs/README.md">Documentation</a> · <a href="docs/roadmap.md">Roadmap</a></p>
</div>

Rift opens as a window inside your Wayland desktop and tiles the native Wayland
apps you start inside it. Eidos, its built-in shell, provides an app launcher
and a workspace panel. A [text-VT backend](docs/native.md) is under development;
the supported test workflow remains nested.

## Try it

From a terminal in your existing Wayland session, install the
[build dependencies](docs/build.md#dependencies) and run these commands from
the source checkout:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug &&
  cmake --build build &&
  env -u WAYLAND_SOCKET ./build/rift
```

With the Rift window focused, press **Super+Enter** to open a terminal (kitty
by default) or **Super+Space** to search for apps. If your desktop intercepts
Super, launch with `env -u WAYLAND_SOCKET RIFT_MOD=alt ./build/rift`. To quit,
close the outer Rift window.

See the [build guide](docs/build.md) for private wlroots installs and renderer
options, or [keyboard and focus](docs/seat.md) to change shortcuts and the
default terminal.
