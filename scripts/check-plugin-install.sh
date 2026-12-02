#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Installs the "plugins" component of a build into a scratch DESTDIR and checks it holds the
# bundled plugins (with the moon frames) and not the example plugin — what the AppImage ships.
#   scripts/check-plugin-install.sh BUILD_DIR LIBDIR
set -eu
build=${1:?usage: check-plugin-install.sh BUILD_DIR LIBDIR}
libdir=${2:?usage: check-plugin-install.sh BUILD_DIR LIBDIR}
dest=$(mktemp -d "${TMPDIR:-/tmp}/qk-plugin-install.XXXXXX")
trap 'rm -rf "$dest"' EXIT
DESTDIR="$dest" cmake --install "$build" --component plugins >/dev/null
dir=$(find "$dest" -type d -path "*/$libdir/qkrellm/plugins" | head -n 1)
[ -n "$dir" ] || { echo "no $libdir/qkrellm/plugins in the plugins component" >&2; exit 1; }
for plugin in cpufreq ping moon; do
    [ -f "$dir/$plugin.so" ] || { echo "missing $plugin.so" >&2; exit 1; }
done
frames=$(find "$dir/moon" -name 'moon-[0-9][0-9].png' | wc -l)
[ "$frames" -eq 32 ] || { echo "expected 32 moon frames, found $frames" >&2; exit 1; }
if find "$dest" -name 'example-hello.so' | grep -q .; then
    echo "the example plugin must not be in the plugins component" >&2
    exit 1
fi
echo "ok: cpufreq, ping, moon and 32 frames in $libdir/qkrellm/plugins"
