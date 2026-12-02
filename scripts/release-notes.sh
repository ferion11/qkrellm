#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Prints the body of the CHANGELOG section "## [X.Y.Z] - <date>", up to the next "## [" heading
# or the link references, without leading and trailing blank lines. Exits 1 when the
# section is missing or empty, so that a release never goes out with empty notes.
#   scripts/release-notes.sh X.Y.Z [CHANGELOG]
set -eu
version=${1:?usage: release-notes.sh X.Y.Z [CHANGELOG]}
changelog=${2:-$(cd "$(dirname "$0")/.." && pwd)/CHANGELOG.md}
notes=$(awk -v heading="## [$version]" '
    index($0, heading) == 1 && (length($0) == length(heading) || substr($0, length(heading) + 1, 1) == " ") { inside = 1; next }
    inside && (/^## \[/ || /^\[[^]]*\]: /) { exit }
    inside { print }
' "$changelog" | sed -e '/./,$!d' | sed -e ':a' -e '/^\n*$/{$d;N;ba' -e '}')
if [ -z "$notes" ]; then
    echo "error: no CHANGELOG section for $version" >&2
    exit 1
fi
printf '%s\n' "$notes"
