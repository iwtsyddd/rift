#!/usr/bin/env bash
# An explicit Vulkan-only opt-in using a fresh sibling of the normal try bundle.
set -euo pipefail

if (( $# < 1 )); then
    printf 'usage: %s <private wlroots usr prefix> [--timed] [vulkan]\n' "${0##*/}" >&2
    exit 2
fi
here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd -- "$here/../.." && pwd)"
usr="$(realpath -e -- "$1")"
shift
base="$repo/.deps/try-after"
if [[ ! -f "$usr/lib/libwlroots-0.20.so" || ! -x "$repo/try" ||
      ! -x "$base/perf" || ! -x "$base/.deps/build/rift" ]]; then
    printf 'Expected the private wlroots prefix and a working normal Rift try bundle.\n' >&2
    exit 1
fi

run="$(mktemp -d "$repo/.deps/try-trim.XXXXXXXX")"
bundle="$run/.deps/try-after"
mkdir -p "$run/.deps/wlroots" "$bundle/.deps/wlroots" "$bundle/.deps/build"
cp -- "$repo/try" "$run/try"
cp -- "$base/perf" "$bundle/perf"
ln -s -- "$base/.deps/build/rift" "$bundle/.deps/build/rift"

# Both scripts prepend their own library directory; keep the override private.
ln -s -- "$usr" "$run/.deps/wlroots/usr"
ln -s -- "$usr" "$bundle/.deps/wlroots/usr"
export LD_LIBRARY_PATH="$repo/.deps/wlroots/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export WLR_VULKAN_STAGE_IDLE_RECLAIM=1
printf 'Rift idle staging opt-in: %s\n' "$run" >&2
exec "$run/try" "$@"
