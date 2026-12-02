#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Prints X.Y.Z for a release tag vX.Y.Z that equals project(VERSION) in CMakeLists.txt;
# otherwise exits 1 with the reason (.github/workflows/release.yml, before any build).
#   scripts/release-version.sh <tag>
set -eu
tag=${1-}
repo=$(cd "$(dirname "$0")/.." && pwd)
version=$(printf '%s\n' "$tag" | sed -n 's/^v\([0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\)$/\1/p')
if [ -z "$version" ]; then
    echo "error: tag $tag is not vX.Y.Z" >&2
    exit 1
fi
project=$(sed -n 's/^ *VERSION \([0-9][0-9.]*\)$/\1/p' "$repo/CMakeLists.txt" | head -n 1)
if [ "$version" != "$project" ]; then
    echo "error: tag $tag does not match project version $project" >&2
    exit 1
fi
printf '%s\n' "$version"
