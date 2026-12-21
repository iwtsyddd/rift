#!/usr/bin/env bash
# Build a private wlroots prefix; never install into the system or change try.
set -euo pipefail

if (( $# > 1 )); then
    printf 'usage: %s [path/to/wlroots-0.20.3.tar.gz]\n' "${0##*/}" >&2
    exit 2
fi
here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd -- "$here/../.." && pwd)"
archive=wlroots-0.20.3.tar.gz
sha=461111b1642392c274d09b661147ed53e71e557c096ff63c9ff1ee1831b9fb62
upstream=https://gitlab.freedesktop.org/wlroots/wlroots/-/releases/0.20.3/downloads/wlroots-0.20.3.tar.gz
mkdir -p "$repo/.deps"
work="$(mktemp -d "$repo/.deps/wlroots-stage.XXXXXXXX")"
if (( $# == 1 )); then
    cp -- "$1" "$work/$archive"
else
    curl -fsSL --connect-timeout 10 --max-time 60 --output "$work/$archive" "$upstream"
fi
printf '%s  %s\n' "$sha" "$work/$archive" | sha256sum --check -
mkdir "$work/src" "$work/prefix"
tar --no-same-owner --no-same-permissions -xzf "$work/$archive" --strip-components=1 -C "$work/src"
(
    cd -- "$work/src"
    patch --batch --forward -p1 < "$here/0001-vulkan-idle-stage-reclaim.patch"
)

# Prefer the system development package when available. Rift can also use its
# existing private Arch libliftoff package without installing it globally.
liftoff="${RIFT_LIFTOFF_PREFIX:-$repo/.deps/wlroots/usr}"
if ! pkg-config --exists 'libliftoff >= 0.4.0'; then
    test -f "$liftoff/lib/pkgconfig/libliftoff.pc" || {
        printf 'Missing libliftoff development files. Set RIFT_LIFTOFF_PREFIX.\n' >&2
        exit 1
    }
    # Keep path expansion in pkg-config, not sed replacement interpretation.
    mkdir "$work/pkgconfig"
    {
        printf 'prefix=%s\n' "$liftoff"
        grep -v '^prefix=' "$liftoff/lib/pkgconfig/libliftoff.pc"
    } > "$work/pkgconfig/libliftoff.pc"
    export PKG_CONFIG_PATH="$work/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
fi

meson setup "$work/build" "$work/src" --prefix=/usr --libdir=lib \
    --buildtype=release --wrap-mode=nodownload \
    -Dexamples=false -Dwerror=false -Db_ndebug=false \
    -Drenderers=gles2,vulkan -Dbackends=drm,libinput,x11 \
    -Dsession=enabled -Dlibliftoff=enabled -Dxwayland=enabled
meson compile -C "$work/build" -j "${RIFT_BUILD_JOBS:-8}"
DESTDIR="$work/prefix" meson install -C "$work/build" --no-rebuild
printf '\nPrivate wlroots prefix: %s/usr\n' "$work/prefix"
printf 'Enable staging reclaim in the Rift process with WLR_VULKAN_STAGE_IDLE_RECLAIM=1.\n'
