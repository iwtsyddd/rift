# Nested Rift smoke (C++)

Run this from an existing Linux Wayland desktop. Rift runs as a normal window
of the current compositor, then hosts one native Wayland client on a second
socket. Do not start it from a TTY, replace the current window manager, change
host settings, or run the test as root.

## 1. Build on the desktop

In host terminal A, use **Bash** from the checkout containing the C++ runtime.
The initial README-only commit does not contain a build.

```bash
git rev-parse HEAD
git status --short
cmake --version | head -n 1
c++ --version | head -n 1
build_dir=$(mktemp -d "${TMPDIR:-/tmp}/rift-cpp-smoke.XXXXXXXX")
cmake -S . -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Debug &&
  cmake --build "$build_dir" &&
  env -u WAYLAND_SOCKET "$build_dir/rift"
```

Record the SHA and whether the tree is clean. If configure or build fails,
stop before launching anything. For missing dependencies, check the exact
module and version requested by CMake; common checks are:

```bash
command -v cmake c++ ninja pkg-config wayland-scanner
pkg-config --modversion wayland-client wayland-server wayland-protocols xkbcommon pangocairo gio-unix-2.0
pkg-config --modversion lua5.5 || pkg-config --modversion lua5.4
pkg-config --list-all | grep -E '^wlroots([[:space:]]|-)'
pkg-config --print-errors --modversion wlroots-0.20
pkg-config --variable=pcfiledir wlroots-0.20
```

For a compatible package already extracted into a private directory, use a
fresh build directory and scope the overrides below to the commands shown.
Set `prefix` to that directory's absolute `usr` path. `--define-prefix`
relocates the extracted `.pc` files rather than using their original `/usr`
paths:

```bash
build_dir=$(mktemp -d "${TMPDIR:-/tmp}/rift-cpp-smoke.XXXXXXXX")
env PKG_CONFIG_PATH="$prefix/lib/pkgconfig" pkg-config --define-prefix --modversion wlroots-0.20
env PKG_CONFIG_PATH="$prefix/lib/pkgconfig" cmake -S . -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Debug -DPKG_CONFIG_ARGN=--define-prefix &&
  cmake --build "$build_dir" &&
  env -u WAYLAND_SOCKET LD_LIBRARY_PATH="$prefix/lib" "$build_dir/rift"
```

A missing or incompatible dependency blocks the live smoke. A CMake build or
unit test is not a rendered frame.

## 2. Connect only the test client to Rift

A must print `WAYLAND_DISPLAY=rift-<PID>`. Copy just the value after `=`
from **this invocation**. An open blank Rift window is not a first client
frame. Do not guess a socket name or evaluate the printed line.

In host terminal B, start **Bash** and define this one-terminal helper:

```bash
rift_client() (
    local host_socket host_path rift_path rift_socket
    host_socket=${WAYLAND_DISPLAY:?start on the existing Wayland desktop}
    : "${XDG_RUNTIME_DIR:?Wayland runtime directory is not set}"
    printf 'Rift socket from terminal A: ' >/dev/tty
    IFS= read -r rift_socket </dev/tty || exit 1
    case "$rift_socket" in
      rift-[0-9]*) ;;
      *) printf '%s\n' 'Refusing socket: expected the rift-<PID> printed by A.' >&2; exit 1 ;;
    esac
    case "${rift_socket#rift-}" in
      *[!0-9]*) printf '%s\n' 'Refusing socket: PID must be numeric.' >&2; exit 1 ;;
    esac
    case "$host_socket" in /*) host_path=$host_socket ;; *) host_path=$XDG_RUNTIME_DIR/$host_socket ;; esac
    rift_path=$XDG_RUNTIME_DIR/$rift_socket
    if ! [[ -S "$host_path" && -S "$rift_path" && ! "$host_path" -ef "$rift_path" ]]; then
        printf '%s\n' 'Refusing socket: missing endpoint or the same socket as the host.' >&2
        exit 1
    fi
    printf 'host=%s  rift=%s\n' "$host_path" "$rift_path"
    exec env -u DISPLAY -u WAYLAND_SOCKET WAYLAND_DISPLAY="$rift_socket" "$@"
)
```

This changes `WAYLAND_DISPLAY` only for the test client and its children,
prevents X11 fallback, and clears any inherited pre-opened Wayland fd. Do not
export the new socket in either host terminal. Do not use `footclient`, as
its server could already be running on the host.

### Preferred client: foot

```bash
rift_client foot --config=/dev/null --title=rift-smoke /bin/sh -i
printf 'foot exit=%s\n' "$?"
```

1. **First frame:** see a terminal prompt and cursor inside Rift. A connection,
   an XDG configure/ACK, or a terminal on the host desktop does not count.
2. **Keyboard:** focus the Rift window, type the following in foot, and press
   Enter. Require a second line showing Rift's socket and the exact marker.

   ```sh
   printf 'socket=%s  %s\n' "$WAYLAND_DISPLAY" rift-key-42
   ```

3. **Resize:** run `stty size` inside foot. Resize the **outer Rift window**
   by several terminal cells in both dimensions, then run `stty size` again.
   Require a corresponding change in the rows and columns; the prompt should
   redraw and still accept input. Record the two size pairs.
4. **Close the client:** type `exit` inside foot. The client should disappear,
   terminal B should report exit 0, and the empty Rift window should stay up.

### Existing fallback: Wofi in native XDG mode

Use this only if foot is unavailable and Wofi is already installed. Unlike the
normal Wofi launcher, this mode reads and prints strings without starting
applications or writing a cache. Report this as a **Wofi smoke**, not a
successful foot run.

```bash
client_dir=$(mktemp -d "${TMPDIR:-/tmp}/rift-smoke-wofi.XXXXXXXX")
printf 'window { background-color: #222; color: #eee; }\n' >"$client_dir/style.css"
rift_client env GDK_BACKEND=wayland XDG_CONFIG_HOME="$client_dir" XDG_CACHE_HOME="$client_dir" \
    wofi --normal-window --dmenu --exec-search \
    --conf=/dev/null --style="$client_dir/style.css" --cache-file=/dev/null \
    --prompt=rift-smoke <<'INPUT'
rift-menu-baseline
INPUT
printf 'wofi exit=%s\n' "$?"
```

In B, paste the Rift socket when requested. Inside the rendered client, type
`rift-key-42` with normal keyboard input. Resize just the outer Rift window
and verify the client redraws and input continues; record both sizes and any
clipping. Press Enter **inside the client**: B must print only the typed token as
the selected value and the client should close. The empty Rift window must
stay up. If the client layout size cannot be verified independently, mark
the resize step partial rather than crediting host geometry alone.

## 3. Close the wrapper and record the result

Close just Rift's outer window using the host's normal close action. A should
return to its shell with status 0 (check `echo $?` immediately), and that
invocation's Rift socket should be gone. The host desktop and its original
socket must remain available. Killing the process is cleanup after a failed
close test, not a pass.

Attach one cropped screenshot containing only Rift or a short journal with:

- Exact SHA and dirty/clean state; host compositor and client name/version;
  wlroots version; GPU, kernel driver and Mesa version. On Arch, use `lspci -nnk` and
  `pacman -Q mesa`; record software rendering separately if used.
- Both socket names; first visible frame; exact typed marker; sizes before
  and after; client and wrapper exit status. Distinguish client sizes from
  wrapper sizes and mark anything unobserved **not run**.

This is not a DRM/VT test and does not establish support for another GPU.

### Optional Vulkan renderer

Pixman is still the default. To try the wlroots Vulkan renderer, use the same
nested smoke steps but change the launch command in terminal A:

```bash
env -u WAYLAND_SOCKET RIFT_RENDERER=vulkan "$build_dir/rift"
```

With a privately extracted wlroots package, also pass
`LD_LIBRARY_PATH="$prefix/lib"` as in the build example above. Vulkan requires
wlroots built with Vulkan support, an accessible GPU render node shared with
the parent Wayland compositor and compatible DMA-BUF formats. It does not open
a DRM output or switch away from the Wayland desktop. An explicit Vulkan
request fails instead of silently falling back to software. If it fails,
unset `RIFT_RENDERER` or set it to `pixman` to run the default renderer.
`rift: Vulkan renderer active` confirms initialization; the client-frame
smoke still checks whether buffers actually present.

### Local QA journal, 2026-12-20

Runtime `b98f587345470176df68b755bda42b29a3691338` (binary SHA-256
`b7054ae06ecb71d0e094b79fb6e61dc7234593823dad9d49f2f6a4f14d374e1c`).
wlroots 0.20.2; Wofi 1.5.3 (GTK, native Wayland/SHM); Hyprland 0.57.2 as
a disposable nested parent on the user's existing Hyprland, with private home,
runtime and D-Bus. Host hardware: AMD Navi 21, amdgpu, Mesa 26.3.1.
Rift used **Pixman software rendering**.

| Check | Observed |
|---|---|
| First client frame | Wofi showed its search field and `rift-menu-baseline` inside Rift. Its protocol log shows a committed SHM buffer. The private parent and child were separate sockets: `/tmp/rq.rVmVo2/wayland-1` and `/tmp/rq.rVmVo2/rift-66475`. |
| Keyboard | A temporary standard-US XKB/evdev virtual keyboard sent keys **only to the private parent**. Wofi received them through Rift's seat. The resized window visibly showed `rift-key-42`; Enter printed exactly `rift-key-42` to stdout. This was not a physical-keyboard test. |
| Resize | The same wrapper changed from `907×464` to `374×316`. While Wofi was mapped it received the matching XDG sizes, repainted and retained the typed text. Wofi requested a fixed widget size, so this does not verify a resizable terminal grid. |
| Close client | Enter exited Wofi with status 0. The empty Rift window remained open. |
| Close wrapper | The private parent sent normal XDG close. Rift exited 0 and removed its socket. The real host socket remained available. |

The initial runtime `bd43c917` rendered but failed the input check because
the nested seat sent XKB format 0 (no keymap). The passing revision sends
format 1. Foot was unavailable and not downloaded; actual hardware rendering,
DRM/VT and the ordinary desktop's physical keyboard were not tested.
