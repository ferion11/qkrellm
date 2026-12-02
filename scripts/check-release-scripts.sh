#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Tests scripts/release-version.sh and scripts/release-notes.sh (ctest packaging.release_scripts):
# a tag that is not vX.Y.Z or not the project version, or a CHANGELOG without the version's
# section, must fail before .github/workflows/release.yml publishes anything.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/.." && pwd)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/qk-release-scripts.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

cur=$(sed -n 's/^ *VERSION \([0-9][0-9.]*\)$/\1/p' "$repo/CMakeLists.txt" | head -n 1)
[ -n "$cur" ] || fail "no project version in CMakeLists.txt"

# release-version.sh
[ "$("$here/release-version.sh" "v$cur")" = "$cur" ] || fail "v$cur should print $cur"
for tag in v9.9.9 v0.9 vtest "$cur" "v$cur-rc1" ""; do
    if "$here/release-version.sh" "$tag" >/dev/null 2>&1; then
        fail "tag '$tag' should be rejected"
    fi
done

# release-notes.sh
cat > "$tmp/CHANGELOG.md" <<'MD'
# Changelog

## [Unreleased]

### Added
- Something later.

## [0.9.1] - 2026-12-10

## [0.9.0] - 2026-12-02

### Added
- About window.

### Changed
- Readable themes.

## [0.8.0] - 2026-11-01

### Added
- Older.

[Unreleased]: https://example.invalid/compare/v0.9.0...HEAD
MD
cat > "$tmp/expected.md" <<'MD'
### Added
- About window.

### Changed
- Readable themes.
MD
"$here/release-notes.sh" 0.9.0 "$tmp/CHANGELOG.md" > "$tmp/notes.md" || fail "0.9.0 notes failed"
cmp -s "$tmp/notes.md" "$tmp/expected.md" || { diff "$tmp/expected.md" "$tmp/notes.md" >&2; fail "0.9.0 notes differ"; }
"$here/release-notes.sh" 0.8.0 "$tmp/CHANGELOG.md" > "$tmp/old.md" || fail "0.8.0 notes failed"
[ "$(cat "$tmp/old.md")" = "### Added
- Older." ] || fail "0.8.0 notes must stop before the link references"
if "$here/release-notes.sh" 0.7.0 "$tmp/CHANGELOG.md" >/dev/null 2>&1; then
    fail "a missing section should fail"
fi
if "$here/release-notes.sh" 0.9.1 "$tmp/CHANGELOG.md" >/dev/null 2>&1; then
    fail "an empty section should fail"
fi
if "$here/release-notes.sh" 0.9 "$tmp/CHANGELOG.md" >/dev/null 2>&1; then
    fail "a prefix of a version (0.9 for 0.9.0) should fail"
fi
echo "ok: release-version.sh and release-notes.sh"
