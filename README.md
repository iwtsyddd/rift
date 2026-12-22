<div align="center">
  <img src="./icon.svg" width="72" height="72" alt="">
  <h1>Rift</h1>
  <p>A tiling Wayland compositor for Linux.</p>
  <p><a href="docs/README.md">Documentation</a> · <a href="docs/roadmap.md">Roadmap</a></p>
</div>

Rift 0.10.1 includes an experimental native backend for Linux text-console
sessions. It drives the display through DRM/KMS and reads input through
libinput, without requiring Hyprland or another parent compositor. Eidos
provides the app launcher, panel and workspaces; nested mode remains available
for testing. See the [keyboard guide](docs/seat.md) for repeat settings and
clipboard screenshots, and [Eidos desktop integration](docs/eidos-desktop.md)
for the session-bus tray and notification service.

## Build

Install the [dependencies](docs/build.md#dependencies), including a
native-capable wlroots build and the libinput and libseat development packages.
From the checkout:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DRIFT_ENABLE_NATIVE=ON
cmake --build build
./build/rift --version
```

CMake should print `Native session backend: DRM + libinput via libseat`.
If it reports the backend is unavailable, see the [build guide](docs/build.md).

## Run directly from a text console

1. Save your work. Switch to a free local text console (for example
   **Ctrl+Alt+F3**) and log in as your normal user. Do not use sudo or SSH.
2. Go to the checkout and start Rift in the foreground:

   ```sh
   ./build/rift --native
   ```

   To select Vulkan for this run, use
   `env RIFT_RENDERER=vulkan ./build/rift --native`.
3. Press **Super+Enter** for a terminal (kitty by default) or **Super+Space**
   for app search. Press **Ctrl+Alt+Escape** to exit to the text console.
   Switch back to your original desktop's VT to return to it.

Native mode is experimental and has no session locking. Keep your existing
login defaults. See the [native guide](docs/native.md) for private wlroots
installs, seat requirements and troubleshooting. To test Rift in a window
instead, run `env -u WAYLAND_SOCKET ./build/rift` from your Wayland desktop.
