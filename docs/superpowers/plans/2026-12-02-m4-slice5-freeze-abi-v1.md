# M4 slice 5 — Freeze plugin ABI v1 — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The plugin ABI becomes **v1.0** and from now on only grows compatibly: the host
accepts any 1.x plugin, the contract is complete in `docs/plugin-api.md` and an ADR, the
headers carry the GPL plugin exception, and the AppImage ships the three plugins
(disabled).

**Architecture:** The version check moves from "exactly this version" to "major 1, any
minor, structs at least as large as in 1.0": the host compares `struct_size` with
per-struct **1.0 sizes** (offset of the last 1.0 field + its size, so they stay right when
fields are appended) and reads only what it knows. Before freezing, the leftover ABI
minors of slices 3–4 are settled, because after 1.0 they could only be added, not fixed.
Packaging installs the `plugins` CMake component into the AppDir.

**Tech Stack:** C11, C++20, Qt 6, Qt Test, CMake presets (outputs under `/tmp/qkrellm`),
`scripts/make-appimage.sh`.

**Spec:** `docs/superpowers/specs/2026-12-01-m4-plugin-abi-v1-design.md` §1, §2.6, §6.2,
§6.6 item 5, §6.7, §7. Rules: `include/qkrellm/AGENTS.md`, skill `abi-change`, skill `adr`.

## Global Constraints

- `QK_ABI_VERSION_MAJOR 1u`, `QK_ABI_VERSION_MINOR 0u`. After this slice: append-only,
  minor bumps; a breaking change needs major 2 and an ADR.
- The host accepts `abi_major == 1` with **any** `abi_minor`; refuses other majors.
  `struct_size` of descriptor, row and option must be **≥ the 1.0 size** (bigger is fine:
  the tail is ignored). Unknown flag bits and non-zero reserved fields are still refused.
- A plugin built against a newer minor must check `QK_HAS_FIELD(host, qk_host_api, …)`
  before calling host functions newer than 1.0 (documented, shown in the example).
- Licence (spec §7, decided): core and plugins GPL-3.0-or-later; `plugin.h` and
  `plugin.hpp` `SPDX-License-Identifier: GPL-3.0-or-later WITH
  LicenseRef-qkrellm-plugin-exception`; text in `LICENSES/qkrellm-plugin-exception.txt`;
  flagged to the maintainer as not legal advice.
- AppImage: ships `cpufreq`, `ping`, `moon` (+ frames), not `example-hello`; the default
  configuration still enables none (nothing looked up at startup).
- Default budget unchanged (A/B against `main`); budget recorded with all three enabled.

## Review Focus

1. A plugin built for 1.0 loaded by a later 1.x host (bigger host structs) and a plugin
   built for a later 1.x loaded by this host (bigger descriptor/row/option, higher minor)
   → both load; the host reads only 1.0 fields — Task 1 (`acceptsNewerMinor`,
   `acceptsLargerStructs`).
2. A v0.x plugin left in `~/.local/share/qkrellm/plugins` after updating → refused with one
   clear warning naming the versions, startup continues — Task 1 (`refusesOldMajor`).
3. A descriptor smaller than 1.0 claiming major 1 (a broken plugin) → refused, never read
   past its end — Task 1 (`refusesSmallerThanV10`).
4. The AppImage started with the default configuration → no plugin loaded; enabling
   `moon` in the AppImage finds its frames through `plugin_dir()` — Task 4
   (`packaging.plugins_install` and a manual AppImage run).
5. A C++ plugin wanting `QK_PLUGIN_SLOW` through `plugin.hpp` → possible without writing
   the descriptor by hand — Task 2 (`abi_cpp` slow descriptor).

---

### Task 1: Version 1.0 and the compatibility rules (host)

**Files:** `include/qkrellm/plugin.h`, new `src/pluginhost/abisizes.h`,
`src/pluginhost/{pluginloader.cpp,pluginmonitor.cpp,pluginoptions.cpp}`,
`tests/unit/plugins/{CMakeLists.txt,testplugin.c}`, `tests/unit/tst_pluginhost.cpp`,
`tests/abi/abi_c11.c`.

**Interfaces — Produces** (`abisizes.h`):
```cpp
/// Sizes of the 1.0 structs: what a 1.x plugin provides at least. Offsets of the last
/// 1.0 field + its size, so they stay right when fields are appended.
inline constexpr std::size_t kDescriptorSizeV1 =
    offsetof(qk_plugin_descriptor, reserved1) + sizeof(std::uint32_t);
inline constexpr std::size_t kRowDescSizeV1 =
    offsetof(qk_row_desc, image_height) + sizeof(std::uint32_t);
inline constexpr std::size_t kOptionSizeV1 = offsetof(qk_option, reserved1) + sizeof(void*);
```
(each `static_assert`ed equal to today's `sizeof`). Loader, `add_row` and the option
validation compare with these instead of `sizeof`. Test plugin variants: `wrong-minor`
renamed `newer-minor` (minor + 1, now accepted), new `old-major` (major 0), `larger`
(descriptor, one row and one option each embedded in a bigger struct with
`struct_size = sizeof(bigger)`), `small` (`struct_size = kDescriptorSizeV1 - 8`).

- [ ] **Step 1: Tests:** `acceptsNewerMinor` (`newer-minor` loads, creates, samples),
  `refusesOldMajor` (`old-major` → "built for another plugin ABI version (0.x; this
  qkrellm takes 1.x)"), `acceptsLargerStructs` (`larger`: loads, its row and option are
  used), `refusesSmallerThanV10` (`small` → "descriptor too small"); the `minor` row of
  `rejectsInvalidPlugins_data` removed. `abi_c11.c`: `QK_ABI_VERSION_MAJOR == 1U`,
  `QK_ABI_VERSION_MINOR == 0U`; every pin message says "v1.0"; the 32-bit block gains
  `offsetof(qk_row_desc, image_height) == 36` and `offsetof(qk_host_api, set_image_png)
  == 64`; value pins grouped in one block.
- [ ] **Step 2:** `ctest --preset dev -R 'pluginhost|abi'`: FAIL.
- [ ] **Step 3:** Implement; the loader message includes both versions; `plugin.h`
  STATUS → "v1.0 — stable: from here on only compatible additions (minor versions)",
  versioning rules in the header comment rewritten for 1.x.
- [ ] **Step 4:** Same ctest PASS; `/tmp/qkrellm/scratch/abi32/run.sh` after regenerating
  `probe.c` from `abi_c11.c`.
- [ ] **Step 5:** Commit `feat(abi)!: plugin ABI v1.0 — accept any 1.x plugin`.

### Task 2: Settle the leftover ABI minors before the freeze

**Files:** `include/qkrellm/{plugin.h,plugin.hpp}`, `src/pluginhost/{plugincontext.h,
pluginmonitor.cpp}`, `tests/abi/abi_cpp.cpp`, `tests/unit/tst_pluginhost.cpp`,
`plugins/example-c/hello.c`.

**Interfaces — Produces:**
```cpp
// plugin.hpp: flags appended (default 0), e.g. QK_PLUGIN_SLOW
template<class T> consteval qk_plugin_descriptor makeDescriptor(
    const char* id, const char* name, const char* version, const char* description,
    std::uint32_t periodMs, const qk_option* const* options = nullptr,
    std::uint32_t optionCount = 0, std::uint32_t flags = 0);
```
Decisions recorded in the header and `docs/plugin-api.md` (behaviour is today's unless
stated):
- `log()` may be called from **any** thread (it was never blocked; documented now).
- `set_text`/`set_image_*`: the **last** call in a round wins (`push`: the first); they
  apply even when `sample()` returns `QK_ERROR`.
- `set_image_rgba` reads `stride * (height - 1) + 4 * width` bytes, only during the call;
  `stride` above `4 * 1024 * 16` is refused (no size overflow on 32-bit hosts).
- `IMAGE` rows need a label too (shown in Preferences, never drawn).
- Every plugin's first round runs on the first tick after `create()` (plugin-api item 4).
- `set_text` misuse warnings: separate flags for wrong thread/phase and unknown row.

- [ ] **Step 1: Tests:** `abi_cpp`: a C++ plugin made with `flags = QK_PLUGIN_SLOW` has
  that flag; its `sample()` calls `set_text` through the fake host, which records it.
  `tst_pluginhost`: `setTextWarningsSeparate` (text-image mode 10: `set_text` to row 99
  then a correct call from another thread → two different warnings), `rgbaHugeStride`
  (mode 11: stride 0x7fffffff → the RGBA warning, nothing published).
- [ ] **Step 2:** `ctest --preset dev -R 'pluginhost|abi'`: FAIL.
- [ ] **Step 3:** Implement; `hello.c` checks `QK_HAS_FIELD(host, qk_host_api, set_text)`
  before calling `set_text` (shows the newer-minor pattern) to label its row "Hello ×N"
  with the step.
- [ ] **Step 4:** Same ctest PASS, plus `--preset dev-clang`.
- [ ] **Step 5:** Commit `fix(abi): settle threading, ordering and size rules before v1`.

### Task 3: Licence exception, ADR, complete plugin docs

**Files:** new `LICENSES/qkrellm-plugin-exception.txt`, `include/qkrellm/{plugin.h,
plugin.hpp}` (SPDX lines), new `docs/adr/0017-plugin-abi-v1.md`, `docs/adr/README.md`,
`docs/adr/0004-stable-c-plugin-abi.md` (status: "Accepted; v0 status and the licence
question superseded by 0017"), `docs/plugin-api.md`, `include/qkrellm/AGENTS.md` (the v0
paragraph replaced by the 1.x rules), `README.md` (one line on plugins and the licence),
`CHANGELOG.md`.

Exception text (wording modelled on the GCC Runtime Library Exception and the Classpath
exception, marked "not legal advice" in the ADR and in the hand-off): permission under
GPL-3.0 section 7 to distribute a plugin that interacts with qkrellm only through the
interfaces declared in `include/qkrellm/plugin.h` and `plugin.hpp` (the
`qk_plugin_entry` symbol and the structures and functions they declare) under terms of
the plugin author's choice; the permission does not extend to modified versions of
qkrellm or of these headers distributed as part of qkrellm, nor to code copied from
qkrellm beyond the headers.

`docs/plugin-api.md`: status "v1.0 (stable)"; contract rewritten for 1.x (versions,
sizes, newer-minor pattern), Licence section, the Task 2 decisions, the bundled plugins,
"Still to come" removed (future minors: mouse callbacks, per spec §3).

- [ ] **Step 1:** Test: `abi.headers_spdx` (CTest running `grep -q` for the exact SPDX
  line in both headers and for `LICENSES/qkrellm-plugin-exception.txt`) — FAIL first.
- [ ] **Step 2:** Write the files; ADR via the `adr` skill (number 0017, index updated).
- [ ] **Step 3:** `ctest --preset dev -R abi` PASS.
- [ ] **Step 4:** Commit `docs: plugin ABI v1 — ADR 0017, plugin licence exception, API reference`.

### Task 4: The AppImage ships the plugins

**Files:** `scripts/make-appimage.sh`, new `scripts/check-plugin-install.sh`,
`tests/CMakeLists.txt` (or `packaging/CMakeLists.txt`, wherever packaging tests live),
`docs/roadmap.md`, `docs/resource-budget.md`.

`check-plugin-install.sh BUILD_DIR`: `DESTDIR=$(mktemp -d) cmake --install BUILD_DIR
--component plugins`, then requires `cpufreq.so`, `ping.so`, `moon.so` and 32
`moon/moon-NN.png` under `<prefix>/<libdir>/qkrellm/plugins`, and no `example-hello.so`.
CTest `packaging.plugins_install`. `make-appimage.sh` installs `--component Unspecified`
and `--component plugins` (stripped).

- [ ] **Step 1:** Add the test; `ctest --preset dev -R packaging`: FAIL until the script
  exists, then PASS (the install rules already exist).
- [ ] **Step 2:** Update `make-appimage.sh`; build the AppImage locally (`scripts/
  make-appimage.sh`, outputs under `/tmp/qkrellm`); run it under Xvfb `:97` with an empty
  config (no plugin loaded: `QT_LOGGING_RULES` debug shows no lookup) and with
  `enabled=moon` (picture shown); kill the instances.
- [ ] **Step 3:** Budget: default A/B against `main`, `--check`, and once with
  `enabled=cpufreq, ping, moon` (`hosts=127.0.0.1`) — record in `docs/resource-budget.md`.
- [ ] **Step 4:** Roadmap: slice 5 and M4 checked, the M4 leftovers moved to a "M4
  follow-ups" list (ping address fallback, moon decode fallback, picture copies…),
  "Next steps" → M5. Commit `build(appimage): ship cpufreq, ping and moon (disabled)`.

### Task 5: Lint, review, hand-off

- [ ] `scripts/lint.sh` clean; `--preset dev-clang` builds and passes too.
- [ ] Fresh final reviewer (opus) over `main..HEAD`, `abi-guardian` (the freeze itself:
  is everything in 1.0 something we can keep forever?) and `perf-reviewer`; fix
  critical/important findings, record minors in the roadmap.
- [ ] Report to the maintainer (Portuguese), including the exception wording for their
  approval as non-legal-advice, and wait for "pode passar para a main".
