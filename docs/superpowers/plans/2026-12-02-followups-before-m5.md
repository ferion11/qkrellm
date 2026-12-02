# Follow-ups before M5 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Clear the small deferred items in `docs/roadmap.md` ("M4 follow-ups" and "Left from the reviews") that are bugs or cheap wins, so M5 starts from a clean list.

**Architecture:** No new subsystem and no ABI change (ABI stays 1.0; `include/qkrellm/` is not touched). Each task fixes one area (plugin host, bundled plugins, window/app, CPU layout, themes and test hygiene) behind its own tests. The items left out are listed below with the reason and stay in the roadmap.

**Tech Stack:** C++20, Qt 6 (Core/Gui/Widgets), C11 plugins, Qt Test, CMake presets (outputs in `/tmp/qkrellm`).

**Spec:** `docs/roadmap.md` lines 115–173 (the follow-up lists), plus ADR 0017 for the frozen plugin contract.

## Global Constraints

- The plugin ABI stays at 1.0: no edit to `include/qkrellm/`; `tests/abi` is unchanged.
- Builds, installs and test outputs live only under `/tmp/qkrellm` (presets).
- Budget: ≤ 2‰ CPU idle default, ≤ 16 MiB private, ≤ 150 ms startup; A/B against main with `benchmarks/measure.sh` (offscreen).
- No allocation on the sampling hot path; only Qt Core/Gui/Widgets.
- Done means: dev, dev-clang, asan and release suites pass, `scripts/lint.sh` is clean, and roadmap and CHANGELOG are updated.
- Branch: `chore/followups-before-m5`. Never push.

## Out of scope (stay in the roadmap, with the reason)

- **nl80211 for Wi-Fi 7/MLO:** needs an ADR and raw generic netlink; it gets a slice of its own.
- **Mouse on plugin rows; killing a stuck `sample()`:** these are ABI minors (1.1), not fixes.
- **A hidden window after the tray goes away:** Qt has no tray-availability signal, and polling costs wakeups.
- **The font database (~10 MiB) after the first menu:** this is inside Qt; it needs a measurement-led change of its own.
- **The window shift after toggling decorations:** it depends on the window manager; it goes with the M5 window work.
- **Picture memory:**
  - three copies kept, and cropping wider than the panel: by design, and bounded by 256 px;
  - libpng messages on stderr: Qt prints them itself.
- **Moon frame that exists but cannot be decoded:** the plugin cannot see the host's decode result. Documented.
- **Preferences:**
  - discovery not cached: it runs only when the dialog opens;
  - list editor, and STRING commas: documented;
  - the order list showing Clock/Battery without pages;
  - the clock preview with non-Latin-1 text.
- **Descriptor id uniqueness:** the id is informational; a plugin's identity is its file name. Record this in the roadmap as "won't do".
- **cpufreq:** CPUs that come online later.
- **Sensors and themes:**
  - a sensor that appears after startup;
  - alpha in background colours;
  - `A`/`a`/`yyyyy` read as literals.

## Review Focus

1. **Apply that changes a plugin's options so a row changes format:** the panel must show the new unit, not the first one registered (Task 1).
2. **Quit with two or more stuck slow plugins:** total wait ≈ one `stopWait`, not one per plugin (Task 1).
3. **A saved window position partly off every screen, or on a screen that is now smaller:** the window must come back fully visible on the nearest screen (Task 3).
4. **A theme name of `..` in the config:** it must not read `<themes>/../theme.ini`; warn and use dark (Task 5).
5. **`[cpu] perCpu=false` then Apply with `perCpu=true`:** the per-CPU charts appear with working histories (Task 4).

---

### Task 1: Plugin host — row keys, metric re-registration, parallel stop, identical pictures

**Files:**
- Modify:
  - `src/pluginhost/pluginmonitor.{h,cpp}` (`hostAddRow`, publishing of images, a new `requestStop()`);
  - `src/pluginhost/plugininstances.{h,cpp}`;
  - `src/core/metricregistry.{h,cpp}`;
  - `src/core/ringbuffer.h` (`clear()` if missing).
- Modify (docs): `docs/plugin-api.md` (state that a key repeated in one instance is refused; this is a clarification, because duplicates never worked).
- Test: `tests/unit/tst_pluginhost.cpp`, `tests/unit/tst_sampling.cpp` (registry), `tests/unit/plugins/testplugin.c` or `textimageplugin.c` (new modes as needed).

**Interfaces:**
- Produces:
  - `MetricRegistry::add(MetricInfo)`: on an existing id whose `unit` (or `label`) differs, replace the info and clear that metric's history. Same handle.
  - `void PluginMonitor::requestStop() noexcept`: asks a slow worker to stop without waiting. Idempotent. Destruction still waits for what is left of `stopWait`.
  - `explicit PluginInstances(PluginLimits limits = {})`; `~PluginInstances()` calls `requestStop()` on every instance first, then destroys them.
  - `hostAddRow`: a key already used by this instance returns `QK_ERROR` with the warning `qkrellm: plugin '<name>': row key '<key>' repeated`.

- [ ] **Step 1: Write the failing tests**
  - `tst_sampling::reAddWithOtherUnitReplacesInfo`: add `{id "x", unit Fraction}` and push 3 samples. Then add `{id "x", unit Hertz}`. Expect: same handle, `info(h).unit == Hertz`, and the history is empty.
  - `tst_pluginhost::repeatedRowKeyRefused`: a test plugin mode that adds `"a"` twice. Expect: the second `add_row` returns `QK_ERROR`, `ignoreMessage` matches the warning, and the instance has 1 row.
  - `tst_pluginhost::quitStopsStuckPluginsTogether`:
    - setup: `PluginInstances inst({.stopWait = 300ms})`, then acquire two slow instances (`slowplugin`, `delayMs=5000`, different names via two settings sections or two copies) and start a round on each;
    - expect: destroying `inst` takes < 550 ms (sequential would be ≥ 600 ms).
  - `tst_pluginhost::samePictureNotRepublished`:
    - setup: a `textimageplugin` mode that sends the same PNG every round;
    - expect: after round 2, `image(row).generation` is unchanged from round 1.
- [ ] **Step 2: Run them and confirm they fail.** Command: `ctest --preset dev -R 'tst_(pluginhost|sampling)' --output-on-failure`
- [ ] **Step 3: Implement.**
  - Duplicate keys: compare against this instance's rows.
  - Identical pictures: compare kind, width, height and bytes with the published image before bumping the generation. One `memcmp` of at most 1 MiB per sample period.
  - Stop: `requestStop()` sets the same stop flag the destructor sets today. The destructor's wait is measured from the first stop request.
- [ ] **Step 4: Run the dev suite and confirm the tests pass.**
- [ ] **Step 5: Commit** `fix(pluginhost): refuse repeated row keys, re-register metrics with a new unit, stop stuck plugins together, skip identical pictures`.

### Task 2: Bundled plugins — ping families, long names, moon reads, cpufreq fallback

**Files:**
- Modify:
  - `plugins/ping/ping.c` and `plugins/ping/pingcore.{h,c}`;
  - `plugins/moon/moon.c`;
  - `plugins/cpufreq/cpufreq.c`.
- Test:
  - `tests/unit/tst_pingcore.cpp`, `tests/unit/tst_pluginhost.cpp`;
  - the cpufreq fixture tree under `tests/fixtures` used by the existing cpufreq tests.

**Interfaces:**
- Produces:
  - `int ping_pick_family(int preferred, int other, const int usable[2])` in `pingcore`: returns the family to use. `usable[0]` is IPv4 and `usable[1]` is IPv6; the value is 1 when that socket opens. Returns 0 when neither family is usable.
  - Ping keeps the first address of each family from `getaddrinfo`.

- [ ] **Step 1: Write the failing tests**
  - `tst_pingcore::pickFamily` should cover:
    - `(AF_INET6, AF_INET, {1,0}) → AF_INET`;
    - `(AF_INET6, AF_INET, {1,1}) → AF_INET6`;
    - `(AF_INET, 0, {0,1}) → 0`;
    - `{0,0} → 0`.
  - `tst_pluginhost::pingLongHostNameWarns`: set `hosts` to a 300-character name plus `127.0.0.1`. Expect one warning containing `host name too long`, and only 1 row.
  - `tst_pluginhost::moonTimeZeroIsEpoch`: set `QKRELLM_MOON_TIME=0`. Expect the text of 1970-01-01 00:00 UTC (compute it with `moon_text` in the test), not the current time.
  - `tst_pluginhost::cpufreqFallsBackWhenAvgUnreadable`:
    - setup: a fixture where `cpuinfo_avg_freq` is a directory (it opens, but `read` fails with EISDIR) and `scaling_cur_freq` holds 1200000;
    - expect: the row's value is 1.2 GHz.
- [ ] **Step 2: Run them and confirm they fail.**
- [ ] **Step 3: Implement.**
  - **Ping:**
    - keep one address per family;
    - make the "socket hint logged" flag per family;
    - choose the family per round with `ping_pick_family`;
    - log names of `NAME_SIZE` characters or more as a warning (`host name too long: <first 32 chars>…`) instead of dropping them silently.
  - **Moon:** `fstat` the frame. A size of 0 or more than 1 MiB uses the RGBA fallback; otherwise allocate exactly that size. `QKRELLM_MOON_TIME` is "set" when `strtoll` consumes the whole string, so `0` means the epoch.
  - **cpufreq:** in `open_frequency`, keep a file only if one `pread` of it succeeds; otherwise close it and try the next one.
- [ ] **Step 4: Run the dev suite and confirm the tests pass.**
- [ ] **Step 5: Commit** `fix(plugins): ping falls back to the other address family and reports long names; moon reads frames by size, MOON_TIME=0; cpufreq falls back when the average is unreadable`.

### Task 3: Window and app — Ctrl+Q, Wayland check, state.ini, restore on screen

**Files:**
- Modify: `src/app/windowsetup.{h,cpp}`, `src/app/main.cpp`.
- Test: `tests/unit/tst_window.cpp`.

**Interfaces:**
- Produces:
  - `bool isWayland()`: `platformName().startsWith(u"wayland")`.
  - `std::optional<QPoint> placeOnScreens(QPoint saved, QSize frame, const QList<QRect>& available)`:
    - if no rectangle intersects the saved frame, return `std::nullopt`;
    - otherwise return the position clamped so the frame lies inside the rectangle it overlaps most. When the frame is larger than that rectangle, align it to the rectangle's top-left.

- [ ] **Step 1: Write the failing tests**
  - `tst_window::placeOnScreens_data` and `placeOnScreens`, with screens `{0,0,1920,1080}` and `{1920,0,1280,1024}` and a frame of 100×400:
    - `(10,10)` → `(10,10)`;
    - `(1850,10)` → `(1820,10)`, because the frame overlaps the first screen most (70 px against 30 px);
    - `(3150,900)` → `(3100,624)`;
    - `(5000,5000)` → nullopt;
    - `(-50,-50)` → `(0,0)`.
  - `tst_window::quitHasCtrlQ`: the menu's Quit action has `QKeySequence::Quit`. The window carries a `QShortcut` or the action is added to it, so Ctrl+Q works without the menu.
  - `tst_window::stateNotWrittenWhenUnchanged`: the restore path does a `move()` to the saved position, then the event loop runs for 2.5 s with a fake timer interval (expose the interval). Expect: the `state.ini` modification time is unchanged.
- [ ] **Step 2: Run them and confirm they fail.**
- [ ] **Step 3: Implement.**
  - `main.cpp` uses `isWayland()` and `placeOnScreens()`. It gets `frame` from `window.frameGeometry().size()` after `ensurePolished`, and uses each screen's `availableGeometry()`.
  - `save` keeps the last saved `QPoint` and returns early when `window.pos()` equals it. The value loaded at start counts as already saved.
  - Ctrl+Q: set `QKeySequence::Quit` on the Quit action and add the action to the window with `Qt::WindowShortcut`.
- [ ] **Step 4: Run the dev suite and confirm the tests pass.**
- [ ] **Step 5: Commit** `fix(app): Ctrl+Q quits, wayland-* platforms detected, state.ini only on real moves, saved position kept on screen`.

### Task 4: CPU layout — per-CPU histories only when shown

**Files:**
- Modify:
  - `src/core/monitors/cpu*.{h,cpp}` (constructor flag);
  - `src/app/layout.cpp:140-150` (pass `m_options->perCpu`), `src/core/config.cpp` (warning).
- Test: `tests/unit/tst_sampling.cpp` (or the CPU monitor test it holds), `tests/unit/tst_layout.cpp`, `tests/unit/tst_config.cpp`.

**Interfaces:**
- Produces:
  - `CpuMonitor(MetricRegistry&, const char* path = "/proc/stat", bool perCpu = true)`: with `perCpu=false`, `cpuCount()` is 0 and no `cpuN.*` metric is registered.
  - Config loading warns `[cpu] aggregate and perCpu are both false: no CPU chart`.

- [ ] **Step 1: Write the failing tests**
  - `CpuMonitor` with `perCpu=false` on the existing `/proc/stat` fixture: `registry.find("cpu0.busy")` is empty, and `busy()` is still sampled.
  - `tst_layout::perCpuOffRegistersNoPerCpuMetrics`.
  - `tst_layout::perCpuToggledOnByApply`: build with `perCpu=false`, then rebuild with `true`. Expect N per-CPU panels, and their metric values update after two samples.
  - `tst_config::cpuBothOffWarns`.
- [ ] **Step 2: Run them and confirm they fail.**
- [ ] **Step 3: Implement.** The `perCpu=false` path skips the per-CPU entries; the line parser still reads the aggregate line.
- [ ] **Step 4: Run the dev suite and confirm the tests pass. Run `measure.sh` A/B against main with `perCpu=false`: private memory should not grow, and should fall by about 56 KiB.**
- [ ] **Step 5: Commit** `perf(cpu): register per-CPU histories only when per-CPU charts are shown; warn when no CPU chart is configured`.

### Task 5: Themes and test hygiene

**Files:**
- Modify:
  - `src/ui/themeloader.cpp` (name check; unknown sections and keys; syntax errors);
  - `src/ui/theme.h` (the comment that points to ADR 0007 should point to the theme ADR in force; check `docs/adr/README.md`).
- Modify (tests):
  - `tests/unit/tst_theme.cpp`, `tests/unit/tst_session.cpp`;
  - `tests/unit/tst_pluginhost.cpp` (`pingAllowed`), `tests/unit/tst_devicecatalog.cpp`;
  - `tests/unit/CMakeLists.txt` (create the empty XDG directory).
- Test fixture: `tests/fixtures/proc/mounts-large` (about 40 KiB, generated by a container-style list; no personal paths).

**Interfaces:**
- Produces:
  - `themePath()` returns empty for `""`, `"."`, `".."` or any name containing `/`. `themeNamed()` then warns `theme '<name>' not found; using dark`.
  - `loadTheme()` adds these warnings:
    - `<file>: unknown section [<s>]`;
    - `<file>: [<s>] unknown key <k>`;
    - `<file>: syntax error` when `QSettings::status() == FormatError`.

- [ ] **Step 1: Write the failing tests**
  - `tst_theme::dotNamesRejected`: `".."` and `"."` give the not-found warning even when `<xdg>/qkrellm/themes/theme.ini` exists.
  - `tst_theme::unknownKeysWarn`: an ini file with `[colors] bogus=#000000` and `[nope] a=1` produces 2 warnings.
  - `tst_theme::syntaxErrorWarns`.
  - `tst_devicecatalog::largeMountsListedWhole`: with the 40 KiB fixture, the last mount point appears in `catalog.mounts`. If this already passes (ProcFile grows to 16 MiB), keep the test and remove the item from the roadmap.
  - `tst_session::cancelLeavesFileAndPanels`: open Preferences, change the theme, press Cancel. Expect: the config file bytes and the panel count are unchanged.
  - Make `tst_session::applyThemeResizes` restore `XDG_DATA_HOME` with a scope guard (`qScopeGuard`) on every exit path.
  - Make `pingAllowed()` check `getgid()` and every group from `getgroups()`.
  - Make CTest create the empty XDG directory with `file(MAKE_DIRECTORY ...)` in the build tree for the env the tests use.
- [ ] **Step 2: Run them and confirm the new tests fail.** The hygiene changes have no failing test; check them by reading the diff.
- [ ] **Step 3: Implement.** Theme keys are checked against the table the loader already uses for colours and sizes, plus the known non-colour keys.
- [ ] **Step 4: Run the dev suite and confirm the tests pass.**
- [ ] **Step 5: Commit** `fix(themes): reject . and .. names, warn on unknown keys and syntax errors; test hygiene`.

### Task 6: Docs, full verification, reviews

**Files:** `docs/roadmap.md`, `CHANGELOG.md`, `docs/configuration.md` (Ctrl+Q, the cpu warning), `docs/resource-budget.md` (the A/B numbers).

- [ ] **Step 1: Update the roadmap.**
  - Remove the items done here.
  - Mark descriptor-id uniqueness "won't do (id is informational)".
  - Keep the out-of-scope items, grouped under one "Deferred" list.
  - Update "Next steps" to point to M5.
- [ ] **Step 2: Add CHANGELOG entries under Unreleased (Fixed / Changed).**
- [ ] **Step 3: Run the dev, dev-clang, asan and release suites, `scripts/lint.sh`, `abi.layout_32bit`, and `measure.sh` A/B (default config and all three plugins).** Expect: all tests pass, the lint is clean, and the budget is within noise or better.
- [ ] **Step 4: Run the final reviews in parallel: an opus general-purpose final reviewer, abi-guardian (Tasks 1–2 touch `src/pluginhost/` and `plugins/`) and perf-reviewer. Then do one fix pass.**
- [ ] **Step 5: Commit** `docs: follow-ups before M5 — roadmap, changelog, budget`.
