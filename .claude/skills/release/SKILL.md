---
name: release
description: Cut a qkrellm release — SemVer bump, CHANGELOG, metainfo release entry and the annotated tag that makes .github/workflows/release.yml publish the AppImage. Use only when the maintainer asks to prepare or publish a release.
---

# Release qkrellm

Never push, tag or publish without explicit maintainer approval for that step.

1. Preconditions: on `main`, CI green, `cmake --workflow --preset dev` and `asan` pass,
   `benchmarks/measure.sh --check` passes; roadmap milestone items ticked.
2. Version (SemVer; app version is independent of `QK_ABI_VERSION_*`):
   - `project(qkrellm VERSION X.Y.Z)` in `CMakeLists.txt`
   - new `<release version="X.Y.Z" date="YYYY-MM-DD"/>` in
     `packaging/io.github.ferion11.qkrellm.metainfo.xml`
   - `CHANGELOG.md`: move Unreleased → `## [X.Y.Z] - YYYY-MM-DD`, update compare links.
3. Validate metadata if tools exist: `appstreamcli validate packaging/*.metainfo.xml`,
   `desktop-file-validate packaging/*.desktop`.
4. Check what the tag workflow will check: `scripts/release-version.sh vX.Y.Z` prints
   `X.Y.Z`, and `scripts/release-notes.sh X.Y.Z` prints the section (the release notes).
5. Commit `chore(release): X.Y.Z`. After the maintainer approves the merge to `main`, that
   commit is pushed **without a tag** (`git push origin main`).
6. Only when every CI job of that exact commit is green: `git tag -a vX.Y.Z -m "qkrellm X.Y.Z"`
   on it, and the tag is pushed (`git push origin vX.Y.Z`); `release.yml` then builds
   `qkrellm-X.Y.Z-x86_64.AppImage` and publishes a normal GitHub release (latest) with those
   notes. Local runs do not replace this: CI uses other Qt builds (Arch, Ubuntu).
7. Gentoo: the maintainer writes the versioned ebuild in the danrepo overlay; do not do it.
   Only `packaging/gentoo/qkrellm-9999.ebuild` (live) lives in this repository.
