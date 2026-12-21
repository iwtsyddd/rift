#!/bin/sh
# Build the QA-only virtual parent in the provided scratch directory.
set -eu
[ "$#" -eq 1 ] || { echo "usage: $0 EXISTING-BUILD-DIRECTORY" >&2; exit 2; }
src=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$1"
pkg-config --atleast-version=0.20.2 wlroots-0.20
protocols=$(pkg-config --variable=pkgdatadir wayland-protocols)
wayland-scanner server-header "$protocols/stable/xdg-shell/xdg-shell.xml" xdg-shell-protocol.h
# --define-prefix also supports a privately extracted wlroots development package.
cc -std=c11 -O2 -Wall -Wextra -DWLR_USE_UNSTABLE -I. -Wl,-rpath-link,"$(pkg-config --define-prefix --variable=libdir wlroots-0.20)" \
    "$src/parent.c" -o rift-qa-parent \
    $(pkg-config --define-prefix --cflags --libs wlroots-0.20 wayland-server xkbcommon pixman-1)
# Test-only observer. No preload is used by the normal compositor.
cc -std=c11 -O2 -Wall -Wextra -fPIC -shared -DWLR_USE_UNSTABLE \
    $(pkg-config --define-prefix --cflags wlroots-0.20 wayland-server) \
    "$src/exit-watch.c" -ldl -o rift-qa-exit-watch.so
# Passive capture for pacing.py; not installed, launched on the private fixture only.
cc -std=c11 -O2 -Wall -Wextra -fPIC -shared -DWLR_USE_UNSTABLE \
    $(pkg-config --define-prefix --cflags wlroots-0.20 wayland-server) \
    "$src/pacing-watch.c" -ldl -o rift-qa-pacing-watch.so
