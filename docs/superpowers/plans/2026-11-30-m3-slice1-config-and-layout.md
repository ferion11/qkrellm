# M3 slice 1 — Configuration file and layout builder Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** qkrellm reads `qkrellm.conf` at startup (panel order and per-type `enabled`), with
versioning and migrations, and builds its panels through a reusable layout builder; with no
file the window is exactly today's.

**Architecture:** A QtCore-only configuration model in `qkrellm_core` (`core/config.h`):
plain structs, `loadConfig`/`saveConfig` over `QSettings`, validation with warnings, and a
migration table. The panel code now in `src/app/main.cpp` moves into
`src/app/layout.{h,cpp}` (new static library `qkrellm_app`), driven by the configuration, so
later slices can rebuild on Apply. `main.cpp` keeps only startup wiring plus `--config PATH`.

**Tech Stack:** C++20, Qt 6 (Core `QSettings`/`QStandardPaths`, Widgets), Qt Test, CMake
presets (outputs under `/tmp/qkrellm`).

**Spec:** `docs/superpowers/specs/2026-11-30-m3-config-and-themes-design.md` (sections 6.1,
6.2, 8 step 1).

## Global Constraints

- Qt ≥ 6.5; link only Qt Core/Gui/Widgets (`budget.qt_modules`); config code in core uses
  QtCore only.
- File: `QSettings` INI at `$XDG_CONFIG_HOME/qkrellm/qkrellm.conf`; `[General]
  configVersion=N`; this slice is version **1**.
- Types and default order, exactly: `clock,cpu,load,mem,swap,disk,fs,net,wifi,sensors,battery,uptime`.
  `wifi` exists in the schema but is **disabled by default** and builds nothing yet (slice 6).
- No file is written by the app in this slice (no Apply yet); an absent file = all defaults.
- Unknown keys ignored; invalid values → default + one warning each; never fail startup.
- A newer `configVersion` is read as far as understood and `saveConfig` refuses to write it.
- Budget unchanged with the default configuration: ≤ 2 ‰ idle CPU, ≤ 16 MiB private,
  ≤ 150 ms startup; no Qt font database before first paint (`tst_bitmaptext`).
- Builds, tests and benchmarks only under `/tmp/qkrellm` (presets); English code and docs.

## Review Focus

1. Hand-edited values (`enabled=yes`, `enabled=` empty, typo'd or duplicated names in
   `order`) → defaults/cleanup with warnings, never a crash — Task 1 tests.
2. The config path is unreadable or is a directory → defaults with a warning — Task 1 test.
3. A file from a newer qkrellm (`configVersion=99`) → read, and `saveConfig` returns false
   without touching the file — Task 1 test.
4. Every panel disabled → the app still starts, paints and exits under
   `--exit-after-first-paint` — Task 3 CTest.
5. The developer's own `~/.config/qkrellm/qkrellm.conf` must not change CTest or
   `measure.sh` results → both run with an empty `XDG_CONFIG_HOME` — Task 3.

---

### Task 1: Configuration model, file I/O, validation and migrations (core)

**Files:**
- Create: `src/core/config.h`, `src/core/config.cpp`
- Modify: `src/core/CMakeLists.txt` (add both files)
- Test: `tests/unit/tst_config.cpp`; modify `tests/unit/CMakeLists.txt`
  (`qk_add_unit_test(tst_config SOURCES tst_config.cpp LIBS qkrellm_core)`)

**Interfaces:**
- Produces (namespace `qk::core`, header `core/config.h`):
  ```cpp
  enum class PanelKind : std::uint8_t {
      Clock, Cpu, Load, Mem, Swap, Disk, Fs, Net, Wifi, Sensors, Battery, Uptime };
  inline constexpr std::size_t kPanelKindCount = 12;
  [[nodiscard]] std::string_view panelKindKey(PanelKind kind);        // "clock", "cpu", ...
  [[nodiscard]] std::optional<PanelKind> panelKindFromKey(std::string_view key);

  struct PanelConfig { bool enabled = true; };

  struct Config {
      static constexpr int kVersion = 1;
      std::vector<PanelKind> order;                    // every kind exactly once
      std::array<PanelConfig, kPanelKindCount> panels{};
      [[nodiscard]] PanelConfig& panel(PanelKind kind);
      [[nodiscard]] const PanelConfig& panel(PanelKind kind) const;
  };
  [[nodiscard]] Config defaultConfig();               // default order; wifi disabled

  struct ConfigLoad {
      Config config;
      std::vector<std::string> warnings;               // one per rejected value
      int fileVersion = 0;                             // 0 = no file / no version key
      bool newerThanSupported = false;
  };
  [[nodiscard]] ConfigLoad loadConfig(QSettings& settings);
  /// false (and writes nothing) when `settings` holds a newer configVersion.
  bool saveConfig(const Config& config, QSettings& settings);
  [[nodiscard]] QString defaultConfigPath();           // <GenericConfigLocation>/qkrellm/qkrellm.conf
  ```
- File keys: `[General] configVersion`, `[General] order` (comma list, written by
  `QSettings` as a string list), `[<kindKey>] enabled` (`true`/`false`).

- [ ] **Step 1: Write the failing tests** in `tests/unit/tst_config.cpp` (each uses a
  `QTemporaryDir` and `QSettings(path, QSettings::IniFormat)`; write raw INI text with
  `QFile` where the test is about hand-edited files):
  - `defaultsMatchTodaysLayout`: `defaultConfig().order` equals the 12 kinds in the
    constraint order; every `enabled` is true except `Wifi`.
  - `keysRoundTrip`: for each kind, `panelKindFromKey(panelKindKey(k)) == k`;
    `panelKindFromKey("CPU")` and `("bogus")` are `std::nullopt` (keys are lower-case).
  - `absentFileGivesDefaults`: path that does not exist → config equals `defaultConfig()`,
    `warnings.empty()`, `fileVersion == 0`.
  - `saveThenLoadRoundTrips`: change order to `uptime,cpu,...` and disable `swap`, save,
    reload → equal; the file contains `configVersion=1`.
  - `orderIsCleanedUp`: `order=cpu,bogus,cpu,mem` → order starts `cpu,mem`, then the other
    10 kinds in default relative order; 2 warnings (unknown "bogus", duplicate "cpu").
  - `badBooleansFallBack`: `[cpu] enabled=yes`, `[mem] enabled=`, `[swap] enabled=FALSE`,
    `[disk] enabled=0` → cpu true + warning, mem true + warning, swap false, disk false;
    exactly 2 warnings (`true/false/1/0`, case-insensitive, are valid).
  - `newerVersionIsReadNotWritten`: `configVersion=99`, `[cpu] enabled=false` →
    `newerThanSupported`, cpu disabled, `saveConfig` returns false and the file bytes are
    unchanged.
  - `unreadablePathGivesDefaults`: the path is a directory → defaults and ≥ 1 warning.
  - `migrationsRunFromFileVersion`: a file without `configVersion` but with keys is treated
    as version 1 (`fileVersion == 1` after load, values read).

- [ ] **Step 2: Run to verify they fail**
  Run: `cmake --build --preset dev 2>&1 | tail -3`
  Expected: compile error, `core/config.h` not found.

- [ ] **Step 3: Implement `core/config.{h,cpp}`** with the interface above. Notes:
  - Parse booleans from `settings.value(key).toString()` yourself (QVariant's `toBool`
    accepts any non-empty string as true).
  - Migrations: `using Migration = void (*)(QSettings&);` and a
    `std::array<Migration, Config::kVersion - 1>` (empty in this slice); `loadConfig` reads
    the stored version (missing key with other keys present → 1; empty file → 0), refuses
    nothing, and applies steps `[fileVersion, kVersion)` to an in-memory copy only — files
    are rewritten only by `saveConfig`.
  - `QSettings::status() != NoError` or a path that is not a regular readable file (when it
    exists) → defaults + warning.
  - `defaultConfigPath()` uses `QStandardPaths::writableLocation(GenericConfigLocation)`.

- [ ] **Step 4: Run to verify they pass**
  Run: `cmake --build --preset dev && ctest --preset dev -R tst_config --output-on-failure`
  Expected: `100% tests passed`.

- [ ] **Step 5: Commit**
  ```bash
  git add src/core/config.h src/core/config.cpp src/core/CMakeLists.txt \
          tests/unit/tst_config.cpp tests/unit/CMakeLists.txt
  git commit -m "feat(core): versioned configuration model over QSettings"
  ```

### Task 2: Layout builder (app library) reproducing today's panels

**Files:**
- Create: `src/app/layout.h`, `src/app/layout.cpp`
- Modify: `src/app/CMakeLists.txt` (new `add_library(qkrellm_app STATIC layout.cpp
  layout.h startupprobe.cpp startupprobe.h)` linking `qkrellm_ui`; the executable links
  `qkrellm_app`), `src/app/main.cpp` (panel helpers and monitor construction move out)
- Test: `tests/unit/tst_layout.cpp`; `tests/unit/CMakeLists.txt`
  (`qk_add_unit_test(tst_layout SOURCES tst_layout.cpp LIBS qkrellm_app)`)

**Interfaces:**
- Consumes: Task 1 `Config`, `PanelKind`, `defaultConfig()`.
- Produces (namespace `qk::app`, header `app/layout.h`):
  ```cpp
  struct LayoutResult {
      std::vector<core::PanelKind> built;  // kinds that produced >= 1 panel, in stack order
      std::size_t panelCount = 0;
  };
  /// Creates the monitors the enabled kinds need (added to `sampler`) and their panels
  /// (added to `window`) in config.order. Kinds whose source is missing (no battery, no
  /// swap, no disks, no load file) are skipped silently, as today. Setup time only.
  LayoutResult buildLayout(const core::Config& config, core::MetricRegistry& registry,
                           core::Sampler& sampler, ui::MainWindow& window);
  ```
- Monitor sharing: `mem` and `swap` share one `MemoryMonitor`; `load` and `uptime` share
  one `SystemMonitor`; a monitor is created only if a kind that needs it is enabled; the
  battery monitor is added only when it has a battery (today's rule).
- Panel content per kind is exactly today's `main.cpp` code (labels, series, colours,
  formats, temperature chart maximum 100 °C, clock month-day/hour:minute).

- [ ] **Step 1: Write the failing tests** in `tests/unit/tst_layout.cpp` (real `/proc`;
  `MetricRegistry registry(256)`, `Sampler sampler(1000ms)`, `MainWindow window(registry)`,
  never shown):
  - `followsConfiguredOrder`: config with only `uptime, mem, cpu, clock, load` enabled and
    `order` starting with those five in that order → `built` equals
    `{Uptime, Mem, Cpu, Clock, Load}` and `panelCount == 5`.
  - `disabledKindsBuildNothing`: every kind disabled → `built.empty()`, `panelCount == 0`.
  - `defaultsAreTodaysStack`: `defaultConfig()` → `built` is a subsequence of the default
    order, starts with `{Clock, Cpu}`, and never contains `Wifi`.
  - `unusedMonitorsAreNotCreated`: only `clock` enabled → after `buildLayout`,
    `registry.size() == 0` (monitors register their metrics when constructed).

- [ ] **Step 2: Run to verify they fail**
  Run: `cmake --build --preset dev 2>&1 | tail -3`
  Expected: compile error, `app/layout.h` not found.

- [ ] **Step 3: Implement `buildLayout`** by moving the panel helpers (`addHwmonPanels`,
  `addLoadPanel`, `addUptimePanel`, `addClockPanel`, `addBatteryPanel`, `latestOf`, the
  inline CPU/Mem/Swap/Disk/fs/net blocks) from `main.cpp` into `layout.cpp`, dispatched by a
  `switch (PanelKind)` over `config.order`; `Wifi` builds nothing. `main.cpp` keeps the
  warnings for invalid CPU/net/mem monitors (move them into the builder next to their
  monitors) and calls `buildLayout(defaultConfig(), …)` for now.

- [ ] **Step 4: Run tests and check the window is unchanged**
  Run: `cmake --build --preset dev && ctest --preset dev --output-on-failure`
  Expected: `100% tests passed`.
  Then compare screenshots of `main` and this branch with the `run-qkrellm` skill
  (xvfb, same machine, release build of each): identical panel stack (values may differ).

- [ ] **Step 5: Commit**
  ```bash
  git add src/app tests/unit/tst_layout.cpp tests/unit/CMakeLists.txt
  git commit -m "refactor(app): layout builder driven by the configuration"
  ```

### Task 3: Read the configuration at startup; docs; budget

**Files:**
- Modify: `src/app/main.cpp` (`--config PATH` option; load and use the config),
  `tests/CMakeLists.txt`, `benchmarks/measure.sh`
- Create: `docs/configuration.md`, `tests/fixtures/config/all-disabled.conf`
- Modify: `docs/roadmap.md` (M3 checkbox "Config schema + migrations" → partly done, Next
  steps), `CHANGELOG.md`

**Interfaces:**
- Consumes: Task 1 `loadConfig`, `defaultConfigPath`; Task 2 `buildLayout`.
- Produces: CLI `--config PATH` (default `defaultConfigPath()`); each load warning printed
  once with `qWarning("qkrellm: config: %s", ...)`; `newerThanSupported` adds one warning
  that the file is from a newer qkrellm and will not be modified.

- [ ] **Step 1: Write the failing CTest** in `tests/CMakeLists.txt`:
  `app.first_paint_all_disabled` runs
  `qkrellm --config ${PROJECT_SOURCE_DIR}/tests/fixtures/config/all-disabled.conf --exit-after-first-paint`
  (fixture: `configVersion=1` and `enabled=false` for all 12 kinds), same properties as
  `app.first_paint`. Add `XDG_CONFIG_HOME=${CMAKE_BINARY_DIR}/empty-xdg` to the
  ENVIRONMENT of both first-paint tests.

- [ ] **Step 2: Run to verify it fails**
  Run: `cmake --build --preset dev && ctest --preset dev -R first_paint --output-on-failure`
  Expected: `app.first_paint_all_disabled` fails (unknown option `--config`).

- [ ] **Step 3: Implement** the option and loading in `main.cpp` (`QSettings(path,
  QSettings::IniFormat)` → `loadConfig` → `buildLayout`); in `measure.sh` export
  `XDG_CONFIG_HOME="$out/bench/empty-xdg"` (created empty) so any binary, old or new, is
  measured with defaults.

- [ ] **Step 4: Verify**
  Run: `ctest --preset dev --output-on-failure` → `100% tests passed`;
  `ctest --preset asan` → passes; `scripts/lint.sh` → `lint: OK`;
  `cmake --build --preset release && benchmarks/measure.sh --check` and
  `QT_QPA_PLATFORM=xcb benchmarks/measure.sh --check --runs 5 --seconds 40` → `budget: OK`
  with startup and private memory within noise of the last rows in `results.tsv`.
  Manual: write `~/.config/qkrellm/qkrellm.conf` with `order=cpu,clock` and
  `[swap] enabled=false`, run the app → CPU above the clock, no Swap row.

- [ ] **Step 5: Write `docs/configuration.md`** (path, `--config`, every key of this slice
  with default and accepted values, type keys and default order, "no file is written until
  Apply", newer-version rule, migrations policy) and update roadmap and CHANGELOG.

- [ ] **Step 6: Commit**
  ```bash
  git add src/app/main.cpp tests/CMakeLists.txt tests/fixtures/config benchmarks/measure.sh \
          docs/configuration.md docs/roadmap.md CHANGELOG.md
  git commit -m "feat(app): read qkrellm.conf at startup (--config); configuration docs"
  ```
