# Private wlroots build for Vulkan staging reclaim

Rift normally uses the regular wlroots library linked at build time or supplied
in its launcher bundle. This directory contains an optional patch, not a
replacement for the system's wlroots package.

The patch applies to the [upstream wlroots 0.20.3 release](https://gitlab.freedesktop.org/wlroots/wlroots/-/releases/0.20.3).
The pinned release archive has SHA-256
`461111b1642392c274d09b661147ed53e71e557c096ff63c9ff1ee1831b9fb62`.
It can also be obtained from the [Void source mirror](https://sources.voidlinux.org/wlroots0.20-0.20.3/wlroots-0.20.3.tar.gz)
and passed as the script's argument. The script accepts only that checksum.
It builds into a fresh folder under `.deps/` using existing development
dependencies and performs no system installation. It does not update `try`.

```sh
tools/wlroots/build-stage-reclaim.sh /path/to/wlroots-0.20.3.tar.gz
```

Omit the argument to fetch the pinned release archive. The build requires Meson,
Ninja, C development headers for the selected wlroots backends, and its Vulkan
shader tools (see upstream build instructions). Set `RIFT_BUILD_JOBS` to change
the default parallelism of 8. If libliftoff is not found by pkg-config, the script
uses Rift's existing private development package at `.deps/wlroots/usr`.
Set `RIFT_LIFTOFF_PREFIX` to supply a different private prefix.

Use the printed `.../prefix/usr/lib` path first in the Rift process's library
path, followed by any private dependency directory for libliftoff. For example,
in an existing Wayland session for a nested smoke run:

```sh
env WLR_VULKAN_STAGE_IDLE_RECLAIM=1 RIFT_RENDERER=vulkan \
    LD_LIBRARY_PATH="/path/from/build/prefix/usr/lib:$PWD/.deps/wlroots/usr/lib" \
    ./.deps/build/rift
```

### Opt-in with the existing `try` launcher

For a checkout that already has the normal `try` and `.deps/try-after` bundle,
start the separate Vulkan test profile from a text VT:

```sh
tools/wlroots/try-stage-reclaim.sh /path/from/build/prefix/usr --timed vulkan
```

Omit `--timed` to keep running until Rift exits as with the usual `try`. The
wrapper prints the isolated `.deps/try-trim.*` path and copies only the two
small launcher scripts. It points both launchers' private library directories
at the new prefix and runs the same Rift binary with
`WLR_VULKAN_STAGE_IDLE_RECLAIM=1`. A normal `try` still uses the original
bundle and does not opt in. Do not install the new library over a system
compositor's dependencies.

## Behavior

The option is enabled only on the patched Vulkan renderer when the renderer is
initialized for a Wayland display and runs on its event-loop thread. A successful
large staging submission arms a one-shot timer. After 10 seconds without
another large upload, the timer checks the completed GPU timeline point without
waiting, recycles staging from finished command buffers, and releases unused
staging blocks beyond a 4 MiB warm capacity. A small panel/cursor upload does
not reserve a free oversized block. Allocations that are still recording,
unsubmitted, active on the GPU, or tagged for readback are left alone. There is
no rendering request from the timer and no change to the number or format of
output buffers. An unusually long GPU operation is left to the existing
completion path rather than polled.

This targets GPU-accessible **system RAM** (GTT on AMD) left over after large
SHM client uploads. It does not lower a client's resolution or report those
bytes as Rift's process PSS or dedicated VRAM.
