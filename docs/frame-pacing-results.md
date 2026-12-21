# Frame pacing: measured results

**Conclusion.** Rift's custom renderer had no presentation-time protocol. Clients
can now request output feedback for sampled content. The nested wire test
reproduces the missing global on the original code and verifies actual
presented/discarded feedback on the fix. There is no evidence that the protocol
omission caused the previously reported 167 ms interval. The available hardware
captures do not justify adding an extra buffer, changing scroll deltas, forcing
a fixed animation rate, or running an idle repaint loop.

## Physical DRM/KMS + Vulkan, 60 Hz

Rift ran on the user's actual display. Two independently captured **after**
runs used the first candidate with working presentation feedback and diagnostics;
they predate the final occlusion, failed-commit and multiplane-fence refinements.
There is no matched physical **before** trace. The earlier baseline only logged
737 intervals near a scroll (mean 18.86 ms, histogram P95 ≤17 ms, max 166.66 ms)
and 752 CPU-side paint+commit durations (max 0.39 ms). Neither exact baseline
percentiles nor the cause of the 166.66 ms sample can be reconstructed.

Presentation times in ms. P99.9 is the maximum below 1,000 intervals.

| After run and interval population | n | P50 | P95 | P99 | P99.9 | Max |
|---|---:|---:|---:|---:|---:|---:|
| A, all (includes idle) | 767 | 16.667 | 283.332 | 599.997 | 6183.303 | 6183.303 |
| A, early visible content/animation demand | 313 | 16.667 | 16.667 | 16.667 | 16.667 | 16.667 |
| A, within 200 ms of wheel activity | 23 | 16.667 | 16.667 | 16.667 | 16.667 | 16.667 |
| A, compositor animation continued | 56 | 16.667 | 16.667 | 16.667 | 16.667 | 16.667 |
| B, all (includes idle) | 634 | 16.667 | 83.333 | 316.665 | 10483.283 | 10483.283 |
| B, early visible content/animation demand | 415 | 16.667 | 16.667 | 16.667 | 33.334 | 33.334 |
| B, compositor animation continued | 53 | 16.667 | 16.667 | 16.667 | 16.667 | 16.667 |

A had two wheel-event groups; B had none. **Neither** is a long hardware scroll.
For each intervening KMS retrace, the analysis checked whether visible damage
or continued animation was known at least 10% of a refresh period before its
deadline. **0 proven missed slots in either run**, not proof of zero eventual
client hitches. 1,911 and 1,410 skipped slots respectively lacked that evidence.
No ready work was recorded in the longest 6.18 s gap; the first recorded demand
in the 10.48 s gap was only ~12 ms before presentation. The largest
request-to-frame values (~165/162 ms) were at **initial modeset**, before
the first painted frame; after that the maxima were 16.60/21.18 ms. Dispatch
to paint P99 was <0.09 ms; paint to CPU submission P99 was 0.310/0.418 ms.
There is no evidence here of a later 167 ms event-loop stall while scrolling.

| Run | CPU %, one core, median/max | Whole GPU %, median/max | Rift PSS MiB, median/max | Rift RSS MiB, median/max |
|---|---:|---:|---:|---:|
| A, 45 s | 0/57.91 | 0/45 | 28.65/28.82 | 78.86/79.05 |
| B, 35 s | 0/47.91 | 0/41 | 28.86/36.12 | 79.03/86.74 |

No valid per-frame GPU duration or native GPU-fence timing was available in
these physical captures. CPU submission and whole-card utilization are not that
duration. A matched physical wheel A/B, physical KMS/Pixman and a real high
refresh panel remain unmeasured.

## Private display: Kitty + less

An isolated client scrolled a 50,000-line file for 18 seconds at 80 input
groups/s. Then it stopped, idled, and opened/closed four additional Kitty
windows. Build base `b399f7b` and the successful-commit path at `382b07e`
were measured sequentially with matching diagnostic instrumentation. A passive
test-only output-present listener sampled the same backend signal in both.
The native *fixture* exercises the native input pipeline and real RADV when
selected, but its output is a virtual timer, **not KMS**. The private nested
parent also does not emit a physical retrace counter. Hardware deadline counts
are therefore **unavailable** in all rows below. The private output is requested
at 60 Hz; its integer-millisecond timer does not model a calibrated display.

Scroll presentation intervals in ms, no idle periods mixed in:

| Path | Renderer | Build | n | P50 | P95 | P99 | P99.9 | Max |
|---|---|---|---:|---:|---:|---:|---:|---:|
| fixture | vulkan | before | 1112 | 16.152 | 16.187 | 16.234 | 17.702 | 17.738 |
| fixture | vulkan | after | 1112 | 16.154 | 16.187 | 16.255 | 17.564 | 17.596 |
| fixture | pixman | before | 1110 | 16.189 | 16.239 | 16.314 | 17.515 | 17.723 |
| fixture | pixman | after | 1109 | 16.191 | 16.229 | 16.296 | 17.743 | 17.768 |
| nested | vulkan | before | 1124 | 16.011 | 16.016 | 16.024 | 16.134 | 16.268 |
| nested | vulkan | after | 1124 | 16.011 | 16.017 | 16.024 | 16.277 | 17.033 |
| nested | pixman | before | 1119 | 16.020 | 16.042 | 16.550 | 23.299 | 24.292 |
| nested | pixman | after | 1123 | 16.012 | 16.020 | 16.046 | 17.406 | 17.532 |

Animation intervals in ms for frames where the prior paint requested another animation frame. Waiting for Kitty to launch or sleeping between operations is not counted.

| Path | Renderer | Build | n | P50 | P95 | P99 | P99.9 | Max |
|---|---|---|---:|---:|---:|---:|---:|---:|
| fixture | vulkan | before | 92 | 16.304 | 16.509 | 16.687 | 16.687 | 16.687 |
| fixture | vulkan | after | 92 | 16.311 | 16.515 | 16.538 | 16.538 | 16.538 |
| fixture | pixman | before | 88 | 16.826 | 17.331 | 18.091 | 18.091 | 18.091 |
| fixture | pixman | after | 88 | 16.800 | 17.240 | 17.915 | 17.915 | 17.915 |
| nested | vulkan | before | 104 | 16.012 | 16.025 | 16.030 | 16.394 | 16.394 |
| nested | vulkan | after | 102 | 16.019 | 16.067 | 16.526 | 16.641 | 16.641 |
| nested | pixman | before | 104 | 16.017 | 16.026 | 16.229 | 16.585 | 16.585 |
| nested | pixman | after | 104 | 16.012 | 16.355 | 16.671 | 16.852 | 16.852 |

Resources during continuous scrolling. Each entry is **median/max**. CPU is one-core percent sampled every ~240 ms; low values are quantized by Linux process ticks. GPU is whole-device AMD busy%, including the parent, clients and other desktop work, not Rift attribution. PSS and RSS are for Rift only and include the enabled trace.

| Path | Renderer | Build | CPU % | GPU % | PSS MiB | RSS MiB |
|---|---|---|---:|---:|---:|---:|
| fixture | vulkan | before | 0.0/8.29 | 9/19 | 35.29/35.51 | 84.96/85.19 |
| fixture | vulkan | after | 4.12/8.24 | 7/18 | 35.23/35.45 | 84.86/85.08 |
| fixture | pixman | before | 0.0/4.15 | 2/14 | 15.69/15.96 | 35.44/35.65 |
| fixture | pixman | after | 0.0/8.3 | 3/12 | 14.94/15.15 | 33.96/34.17 |
| nested | vulkan | before | 4.14/8.3 | 5/17 | 29.76/30.18 | 85.51/85.93 |
| nested | vulkan | after | 4.14/8.3 | 3/14 | 29.71/30.13 | 85.59/86.01 |
| nested | pixman | before | 4.15/8.3 | 1/14 | 23.96/24.37 | 47.72/48.12 |
| nested | pixman | after | 4.15/8.31 | 0/12 | 24.06/24.46 | 47.73/48.14 |

Across these eight runs the idle observation windows each had **zero**
presentation events. All had zero trace-buffer drops. No compositor render
timer was supported on this setup. With all-plane write-fence export in the
final trace, Vulkan's paint start → kernel-reported last buffer write-fence
signal during scrolling was P95 **0.845 ms** on the native fixture (1,113
samples) and **0.741 ms** nested (1,125). This includes CPU preparation and
queue delay, and is not pure GPU execution time. Pixman uses CPU rendering;
no DMA-BUF completion timing was recorded.

One pair per configuration is not enough to call small differences speedups
or regressions. Independent four-Kitty pixel tests found identical settled
glyph bounds and hashes in all four windows, on both renderers, before and
after. They also stopped the compositor gracefully with a client still mapped:
zero post-loop texture uploads. Separate wire tests validated full and
fractional axis values, stops, presentation/discard, supersession, popups,
and fully-covered/revealed surfaces. All 20 CTest cases passed.

## High-refresh limits

The timing-analysis regression cases cover 60, 75, 120, 144, 165, 240 and
260 Hz. A physical monitor was tested at **60 Hz only**. At a requested
260 Hz on the private nested headless timer, the Vulkan client produced
1,244 scroll intervals. A separate population of 517 continued-animation
intervals had P50/P95/P99/P99.9/max of 3.009/3.903/4.439/4.583/4.583 ms.
That is an exercise in elapsed-time scheduling, **not** proof of meeting a
3.846 ms deadline on physical 260 Hz hardware. GPU, modeset and client event
traces on a physical high-refresh output are needed for that conclusion.

For capture instructions and limitations see [Tracing frame pacing](frame-pacing.md).
