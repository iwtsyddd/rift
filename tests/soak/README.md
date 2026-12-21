# Opt-in nested soak

No real desktop session is required. A private wlroots headless/Pixman parent
hosts one unmodified Rift process at 1280×720. The parent reads keyboard
events only from a pipe; it does not open a host Wayland socket, VT, KMS
output or hardware seat. Clients use a fresh mode-0700 runtime/home, an
isolated catalog and no session or system bus. No downloads or installation.

Requires the existing Linux build dependencies (including wlroots 0.20.2+ in
the 0.20 series), Python 3 + Pillow, grim, Kitty and Vim. Requires Linux
`/proc/PID/smaps_rollup`. From the repository root:

```sh
parent_build=$(mktemp -d)
tests/soak/build-parent.sh "$parent_build"
python3 tests/soak/run.py "$parent_build/rift-qa-parent" /path/to/build/rift soak 1800
```

If using a privately extracted wlroots package, set its lib/pkgconfig directory
in `PKG_CONFIG_PATH` when building and its lib directory in `LD_LIBRARY_PATH`
when running. No CMake, compositor, system or host settings are changed.

- **tiles.py PARENT RIFT** opens four actual Kitty windows on a private
  1860×1000 output. It checks glyph pixels, a stalled Kitty during reflow,
  native pointer coordinates, blank-space input, default close after shortcut
  and child exit, and a custom/disabled close. Add
  `--render-node /dev/dri/renderD128` to use an installed Vulkan driver on
  a render node (no KMS/seat), or `--baseline` only with the pre-fix binary
  to reproduce the stretching. Add `--pacing` for repeated focus, open/retile
  and close/retile with per-commit damaged pixels, time from the test action,
  compositor main-thread CPU time and a quiet idle check. The test stops
  Rift gracefully with a client still mapped; a QA-only observer verifies no
  textures are uploaded after the loop returns. `--pacing report` measures
  older binaries without asserting local damage or a clean upload count. The open sample
  includes launching Kitty; neither clock measures physical input-to-photon.
  Screenshots and results stay in its scratch dir.
- **theme-reload.py PARENT RIFT** checks that the live panel retains the\n  previous theme when a GLSL reload fails, then updates on successful compilation.\n- **desk-strip.py** takes the same parent and Rift paths. It captures the actual strip
  and tests sparse workspace IDs, hidden empty workspaces, click routing, focus,
  grabs and fullscreen. Append `--tiny` to verify every keyboard shortcut and
  the single current workspace marker on a 42-pixel-wide private output.
  `--motion-popup` instead checks removal of an out-of-tile native popup
  while a Lua open track holds its parent at 65% scale.
- **wallpaper.py PARENT RIFT** uses synthetic PNGs and a private 1080p Pixman
  parent. It checks center-cover after two live resizes, one file open per
  changed image, no extra opens on unchanged reload or at idle, full-theme
  rollback and stable FD sets after 32 corrupt reloads, bad startup fallback,
  alpha (including backdrop-only changes), fullscreen and status click routing. It saves screenshots and process memory samples in its scratch dir.
  To repeat on Vulkan add `--render-node /dev/dri/renderD128` and, if the
  isolated data paths hide the installed manifest, an explicit `--icd` path
  (for example `/usr/share/vulkan/icd.d/radeon_icd.json` for RADV).
- **quick.py** is a separate [quick-settings acceptance test](../../docs/quick-settings.md#verify-without-touching-your-desktop). The parent accepts synthetic clicks as well as keys, all from its private pipe.
- **bench** runs the common 09.5/09.6 path: open two actual Kitty terminals
  through a shortcut and the application launcher, verify tiling and routed
  keyboard input, open/close Eidos, and exit both clients.
- **workspaces** adds sending without following, switching, an empty workspace,
  restoration of keyboard input, legacy binding precedence and an exact file
  edit through a third Kitty running real Vim.
- **soak** repeats checked switches on two workspaces roughly every 20 seconds,
  periodically saves an edit in Vim and closes/relaunches a terminal. The
  requested monotonic duration starts after the short checks; there is no
  accelerated-clock mode. Short durations are diagnostics, not long soaks.

The runner prints its own private `/tmp/…` directory. Only that directory holds
run evidence (screenshots, child logs and `report.json`; `partial.json` while
soaking); remove it and the temporary parent build when no longer needed.
Failures are not passes. Run with assertions enabled, not Python `-O`.

RSS/PSS/private are five-sample medians in KiB for the **Rift process only**.
PSS shares mapped memory proportionally; exclude parent, apps and GPU memory.
Compare the same release flags, app versions, fixture and host conditions;
alternate binaries and do not leave other Rift instances running for A/B.
The timing sample measures a pipe write to a new wrapper buffer and the next
**virtual** presentation notification during launcher open. It is not a GPU
frame time, hardware FPS, physical input-to-photon time, or a leak proof.


### Keyboard layout and focus

Using the headless parent built above, run
`python3 tests/soak/keyboard.py /path/to/parent-build /path/to/rift`.
The harness drives a private `us,ru` XKB map through real host Alt+Shift and
verifies the raw child Wayland events and decoded Cyrillic/Latin keysyms.
It also covers ordinary and consumed Super chords, focus changes with held
keys, inherited keys, capability removal/restoration, and launcher dismissal.
Append the path to the same build's `rift-eidos-test` to also verify the
live Eidos label against pixel references with grim/Pillow. This covers
focus, detach, reload, fullscreen, single and replaced keymaps, invalid
snapshots, an inert label, and no buffer commits at idle or for unchanged
layout. It does not connect to a live desktop or a hardware input device.

### Key repeat

The keyboard suite checks the announced client rate, physical down/up counts,
Eidos text, Space, Backspace and navigation, hot reload including disabling
repeat and consumed shortcuts. Set `RIFT_QA_KEY_REPEAT_KITTY=1` to also
verify repeated PTY bytes and their cessation after release in real kitty,
inside either the private nested fixture (`keyboard.py`) or the native seat
simulation (`../native/seat.py`). Neither needs the user's desktop or keyboard.
