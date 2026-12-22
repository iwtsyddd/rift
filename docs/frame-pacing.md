# Measuring frame pacing

A compositor that has nothing to display should not repaint. In particular a
167 ms gap between successive flips is not evidence that rendering a frame
took 167 ms. The short `RIFT_SCROLL_STATS=1` report groups **any** flip in a
200 ms window after a wheel event; use that summary for orientation, not for
counting missed deadlines.

## Capture

Set `RIFT_FRAME_TRACE=1` on an isolated test run. The ordinary logging path
is unchanged. For example, from a free physical VT with the correct runtime
dependencies and normal seat permissions:

```sh
RIFT_RENDERER=vulkan RIFT_FRAME_TRACE=1 /path/to/rift --native 2>rift-vulkan.log
python3 tools/frame-pacing.py rift-vulkan.log
```

For nested mode omit `--native` and start on a test Wayland parent. Substitute
`pixman` to test the CPU renderer. Use the same binary build type, display
mode, theme, client, window geometry and content for each side of an A/B
comparison. Record continuously scrolling a long local document, then a
deliberate idle gap, and a repeated window animation. Do not mix startup,
application launch or time spent reading a page into a continuous animation.
Read per-process CPU/PSS and device GPU busy separately; a whole-device counter
is **not** per-Rift GPU usage. Finish Rift normally (or SIGTERM its own PID)
to flush the trace. Do not take a live seat away from another session.

## What the log means

- Timestamped axis groups are dispatch events, not reconstructed device
  acquisition or input-to-photon timing. No keys, positions or app identifiers
  are logged. Content markers identify damage/callback intent on mapped visible
  **root toplevels**, not every subsurface or every reason for scene damage.
- `frame` is the output's frame event; `request` is a Rift scheduling request;
  `needs` is a wlroots backend request. Coalesced requests are normal.
  `animation` means an existing compositor animation requested a *next* frame.
  `callbacks` counts queued surface callbacks at the scene's dispatch point;
  sending a frame callback does not mean a presentation occurred.
- Output commit sequence joins paint, submission and backend presentation.
  The monotonic CPU clock measures frame handling; the feedback's `when`,
  refresh prediction, sequence and flags describe actual or backend-emulated
  presentation. A headless presentation is never a hardware measurement.
  Unsupported/approximate clocks, cadence changes and missing sequence flags
  must not be used to count hardware misses.
- `gpu_duration` is available only if the renderer implements the optional
  wlroots timer. For DMA-BUFs on Linux, `fence` passively exports
  the existing write dependencies of all planes: readiness is observed on the event loop,
  without adding a fence or blocking on one. Its observation is an upper
  bound; a stub/already-signalled fence or an unavailable kernel timestamp is
  **not** a GPU execution duration. No query or observer is used by default.
- Percentiles use nearest ranks on original nanoseconds with their sample count.
  With fewer than 1,000 intervals P99.9 is the maximum, not a reliable separate
  tail estimate. For low-rate scenes read the undivided interval **and** the
  interval with early observed content/animation demand. Where reliable
  hardware timing is present the report compares vertical retrace counters,
  observed readiness and a 10% period margin. It distinguishes an unserved
  refresh with known demand from an intervening refresh without proven work;
  neither proves the GPU or a particular client caused the delay.
- Up to 131,072 small events are buffered only when tracing. There are no
  periodic samples, background redrawing or per-event disk writes. This
  diagnostic mode consumes extra RAM as records are written. A truncated
  trace is marked incomplete. GPU watcher slots and driver coverage are
  bounded; missing samples are reported, not filled with zeroes.

Rift's window/launcher animation interpolation already uses elapsed monotonic
time; the next evaluation is requested on a backend frame event only while
needed. The stable presentation-time global lets clients request real
presentation feedback for a sampled surface; custom rendering must mark the
actual surface before committing the output, including popups. A completely covered sampled rectangle is not reported as
presented. Only proven opaque pixels can erase an earlier client's covered
area; transparent or uncertain regions do not. Rift never waits for a pixel
readback to answer a timing request. A failed
output commit immediately discards its pending feedback. This does not
replace Wayland frame callbacks or change scroll deltas.

## Repeatable private client benchmark

Build `tests/soak/build-parent.sh` as described in
[the private soak suite](../tests/soak/README.md). Run consecutive comparisons,
not two simultaneous compositors competing for the GPU:

```sh
python3 tests/soak/pacing.py /path/to/baseline-build /path/to/candidate-build \
    /path/to/parent-build/rift-qa-parent --render-node /dev/dri/renderD128
```

It creates a fresh HOME, seat, display and document for each run, uses real
Kitty + less, and captures output feedback on each binary with the same
test-only observer. The fixture takes the compositor's native input path using
a headless output; it does not perform KMS scanout. The private parent covers
the nested path. Raw files stay in the reported temporary directories. The
motion window includes application-launch and idle gaps; use the trace's
`interval_compositor_animation` metric to isolate subsequent animation frames.
A headless timer requested at 260000 mHz is **not** a physical 260 Hz panel.

From a terminal inside the running Rift session:

```sh
rift --stats
```

This one-shot command queries the local compositor named by `WAYLAND_DISPLAY`.
It prints its PID, renderer, current proportional set size (PSS) and
DRM-reported **resident VRAM** for this process, in MiB and KiB. This VRAM
accounting deduplicates cloned descriptors by DRM client ID and device.
It uses `drm-resident-vram` or AMD's older alias `drm-memory-vram`, not
DRM allocation totals or whole-card memory. Shared buffers may be counted
by distinct DRM clients. A driver that doesn't export resident VRAM is
reported as unavailable, not zero.

Rift reads its own `/proc/self/smaps_rollup` and `/proc/self/fdinfo` on
demand at most once per second; there is no background sampler or daemon.
For programs, `rift_stats_v1` offers `sample(pss_kib, renderer)` per bind;
a negative PSS indicates unavailable. Protocol version 2 sends
`vram(available, hi, lo)` before `sample`, with the two unsigned words
forming a KiB value when available. Version 1 remains valid.
