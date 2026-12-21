# Experimental text-VT session

`rift --native` requests a local seat through wlroots/libseat. It uses the
first usable connector on the selected GPU and feeds the seat's libinput
keyboards and pointer devices to Rift. Focus, workspace bindings, the
launcher, pointer hit testing and window dragging use the same paths as
nested mode. There is no parent compositor. Plain `rift` remains nested:
it never falls back to hardware.

## Run a supervised test

Use a normal user's foreground shell on a separate **active local text VT**.
Do not start this from a terminal emulator, SSH, sudo or a display manager.
Leave the existing session and login configuration unchanged. Hardware
coverage is limited; save open work and keep a recovery login available. There is **no screen lock**.

From the checkout, a time-limited first run with the project's private wlroots
prefix is:

```sh
env LD_LIBRARY_PATH="$PWD/.deps/wlroots/usr/lib" timeout --foreground -k 5s 45s ./.deps/build/rift --native
```

With a system wlroots build use `timeout --foreground -k 5s 45s ./build/rift --native`.
The timeout is a fallback, not proof of VT recovery. Rift refuses a graphical
session or non-VT before it asks the broker for a device. Seat access belongs
to the logged-in user through logind or seatd; do not grant raw input-device
permissions to make a failing run succeed.

- **Mod+Enter** launches your configured terminal in Rift. **Ctrl+Alt+Escape**
  exits. SIGTERM also requests clean shutdown.
- **Ctrl+Alt+F1 … F12** asks the seat broker to switch VT. This is native-only.
- At least one usable keyboard must be present at startup. Devices can be
  removed and added once the session is running.
- Cursor movement, buttons and wheel work through the native pointer adapter.
  Multiple keyboards share one XKB state. Touch and tablet input are not wired.
- For English/Russian with Alt+Shift add these to `rift.conf` and restart:

  ```ini
  xkb_layout = us,ru
  xkb_options = grp:alt_shift_toggle
  ```

  Omitted settings use XKB defaults. This does not change the UI language or
  the keymap in nested mode.

## Diagnose a window that won't tile

On the same text VT, re-run the command above with `RIFT_TRACE_WINDOWS=1`
in the environment. Keep stderr separately if you want to send the result.
Open the terminal and the affected app using the same launch method as before;
check whether both appear and try Mod+J and Mod+M. Exit before sharing only
the lines starting with `rift-window `. They contain process and window IDs,
workspace, requested/assigned maximize and fullscreen states (in that order),
minimum size, committed geometry, assigned tile and window-management
actions. Unset the variable to turn logging off. The trace is capped at
256 events and never records titles, paths, app IDs, typed keys or contents.

## What has been tested

`native-cli-guard` exercises the real executable's refusal paths. The
`native-seat-simulation` test replaces only the hardware adapter with wlroots
headless output and in-process input devices. A real Wayland client verifies
layout changes, shortcuts, pointer events, shared device state, hotplug,
pause/resume and orderly exit. Neither test opens a GPU seat or an evdev
device. The [seat API](https://wlroots.pages.freedesktop.org/wlroots/wlr/backend/session.h.html)
and [libinput backend](https://wlroots.pages.freedesktop.org/wlroots/wlr/backend/libinput.h.html)
are provided by wlroots.

On an RX 6800 XT, physical DRM/KMS Vulkan runs on a 60 Hz display presented
real clients. Manual checks exercised keyboard, pointer and a switch away
and back to the same Rift session. The [pacing report](frame-pacing-results.md)
separates those hardware captures from isolated tests. Extended suspend/resume,
failure recovery across hardware, additional GPUs and multi-output operation
are not qualified. Do not make Rift the default login session.

On a VT switch the kernel may reject a KMS atomic commit before libseat has
delivered its inactive notification. Rift keeps the session and clients alive,
waits for seat activation, and fully damages the next frame. There is one
deferred retry if the same text VT still owns the foreground; persistent
failures remain errors. No output polling or seat-permission changes are
needed. The DRM backend may also remove the selected connector during the handoff,
before the inactive notification. Rift detaches the old output, stops
forwarding input and keeps the Wayland socket and clients alive. A newly
advertised connector is modeset when the local seat and VT are active;
the scene and focus then resume on the replacement output. This also covers
reconnecting the sole monitor. Losing the DRM backend itself is still fatal.

For an unexpected exit, start with `RIFT_TRACE_LIFECYCLE=1 rift --native`.
The `rift-lifecycle` lines distinguish requested VT switches, seat
activation, signals, the emergency shortcut, and lost outputs or backends.
A graphics teardown warning printed after an exit reason is not itself
the exit reason. The trace does not record ordinary input or app names.
