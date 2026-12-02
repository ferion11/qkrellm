# 0017 — Freeze the plugin ABI at v1.0 and license its headers with a plugin exception

- **Status:** Accepted
- **Date:** 2026-12-02
- **Deciders:** maintainer + agent session (design approved in
  `docs/superpowers/specs/2026-12-01-m4-plugin-abi-v1-design.md`, approach A and licence
  option B)

## Context

ADR 0004 set the shape of the plugin interface (a C11 header, plugins never link Qt, the
host draws) and left two things open: the ABI stayed **v0 (unstable)** until milestone M4,
and the licence of the header for non-GPL plugins was undecided.

M4 built the interface in five slices (v0.2 → v0.5) and exercised every part of it with
three real plugins written against the public headers only: `cpufreq` (rows, charts,
options), `ping` (a slow plugin on its own thread, lists, unprivileged ICMP) and `moon`
(text rows, PNG and RGBA pictures, data files through `plugin_dir()`). Three reviews per
slice (final, `abi-guardian`, `perf-reviewer`) settled the rules a frozen ABI has to keep
forever — threading, ordering of calls, size limits — before this freeze.

A plugin is in-process (`dlopen`): a crash in it crashes qkrellm. Out-of-process plugins
were rejected in the design (a few MiB per process against the project's budget).

## Decision

1. `QK_ABI_VERSION_MAJOR 1`, `QK_ABI_VERSION_MINOR 0`. From here on the ABI only grows
   compatibly: fields and function pointers are appended to the structs (each marked
   "since 1.N"), enum values and flag bits are added, and the minor version goes up.
   Anything incompatible needs major 2 and a new ADR.
2. A 1.x host loads any plugin with `abi_major == 1`, whatever its minor. It requires
   `struct_size` of the descriptor, row descriptions and options to be at least their
   **1.0 sizes** (`src/pluginhost/abisizes.h`) and ignores what follows. Unknown flag bits
   and non-zero reserved fields stay refused. Flag words are split: bits 0–15 must be
   understood (unknown ones refuse the plugin or row), bits 16–31 are advisory (ignored when
   unknown), so a later minor can add flags an older host may safely skip. A plugin built
   for a later minor checks `QK_HAS_FIELD(host, qk_host_api, …)` before calling host
   functions newer than its host, and `host->abi_minor` before using newer flags, formats or
   option types. A build for another major found first on the search path is skipped with a
   warning naming it.
3. The contract of 1.0 is `docs/plugin-api.md` and the comments of `plugin.h`, including:
   `create`/`destroy`/`add_row` on the main thread; `sample` there too unless
   `QK_PLUGIN_SLOW` (then on a host thread of its own, results published at the next tick,
   overdue rounds skipped, at most 2 s wait on destroy before the instance is abandoned);
   `log` from any thread; `push` first-wins, `set_text`/`set_image_*` last-wins; the size
   limits (31 UTF-16 units, PNG ≤ 1 MiB and ≤ 1024 px a side, RGBA 1..1024 px, stride ≤
   64 KiB, picture rows 1..256 px, 64 rows, 64 options).
4. The headers `include/qkrellm/plugin.h` and `plugin.hpp` are
   `GPL-3.0-or-later WITH AdditionRef-qkrellm-plugin-exception`
   (`LICENSES/AdditionRef-qkrellm-plugin-exception.txt`, the SPDX 3 / REUSE form for a
   custom exception; the spec's `LicenseRef-` form is not valid after `WITH`): an
   additional permission under GPL-3.0
   section 7 to distribute a plugin that interacts with qkrellm only through those
   headers under any terms. It does not cover qkrellm itself, modified versions of it, or
   code copied from the rest of qkrellm (bundled plugins included), which stay
   GPL-3.0-or-later. The example plugin (`plugins/example-c/`) is 0BSD, so that it can be a
   template for plugins under any licence. The wording is the project's own, modelled on the GCC Runtime Library
   Exception and the Classpath exception; it is **not legal advice** and has not been
   reviewed by a lawyer.
5. Plugins stay in-process, as in ADR 0004.

This supersedes ADR 0004's "Until M4 the ABI is v0 (unstable)" and its open licence
question; the rest of ADR 0004 stands.

## Consequences

- Third-party plugins can be written now and keep working across 1.x releases; the
  bundled ones (shipped in the AppImage, disabled by default) are the reference.
- Every later change to `include/qkrellm/` must be additive: `tests/abi/abi_layout.h` pins
  every 1.0 field and value on 32- and 64-bit (`abi.layout_32bit`; keep the pins, add new
  ones), `tst_pluginhost` keeps
  loading plugins built "for a later minor" (`newer-minor`, `larger`) and refusing 0.x;
  `abi.headers_spdx` checks the licence lines; the `abi-guardian` agent reviews every diff.
- `src/pluginhost/abisizes.h` asserts that the header's structs equal the 1.0 sizes; the
  first append must turn those asserts into "≥" and leave the 1.0 sizes as they are.
- Known gaps, left for minors: mouse interaction with plugin rows (spec §3); a plugin
  cannot be stopped inside a stuck `sample()` (it is abandoned); in-process crashes.
- Revisit with major 2 only if the 1.x rules block something a real plugin needs.
