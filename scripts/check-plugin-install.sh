#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Installs the "plugins" component of a build into a scratch DESTDIR and checks it holds
# exactly the listed bundled plugins (moon with its 32 frames) and never the example plugin —
# what the AppImage ships and what the per-plugin options (QKRELLM_PLUGIN_*) select.
#   scripts/check-plugin-install.sh BUILD_DIR LIBDIR [PLUGIN...]
set -eu
build=${1:?usage: check-plugin-install.sh BUILD_DIR LIBDIR [PLUGIN...]}
libdir=${2:?usage: check-plugin-install.sh BUILD_DIR LIBDIR [PLUGIN...]}
shift 2
dest=$(mktemp -d "${TMPDIR:-/tmp}/qk-plugin-install.XXXXXX")
trap 'rm -rf "$dest"' EXIT
DESTDIR="$dest" cmake --install "$build" --component plugins >/dev/null
found=$(find "$dest" -name '*.so' -exec basename {} .so \; | sort | tr '\n' ' ')
expected=$(printf '%s\n' "$@" | sed '/^$/d' | sort | tr '\n' ' ')
[ "$found" = "$expected" ] || { echo "plugins component: expected '$expected', found '$found'" >&2; exit 1; }
if [ $# -eq 0 ]; then
    echo "ok: no plugin in the plugins component"
    exit 0
fi
dir=$(find "$dest" -type d -path "*/$libdir/qkrellm/plugins" | head -n 1)
[ -n "$dir" ] || { echo "no $libdir/qkrellm/plugins in the plugins component" >&2; exit 1; }
frames=0
[ -d "$dir/moon" ] && frames=$(find "$dir/moon" -name 'moon-[0-9][0-9].png' | wc -l)
case " $expected " in
*" moon "*) [ "$frames" -eq 32 ] || { echo "expected 32 moon frames, found $frames" >&2; exit 1; } ;;
*) [ "$frames" -eq 0 ] || { echo "moon frames installed without moon" >&2; exit 1; } ;;
esac
echo "ok: $expected in $libdir/qkrellm/plugins"
