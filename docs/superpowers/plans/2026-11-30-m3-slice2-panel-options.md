# M3 slice 2 — Panel options, device selection, per-CPU charts Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `qkrellm.conf` can express the maintainer's whole setup: per-CPU charts, chart
on/off and height per type, memory without total, fans without unit, chosen sensors,
interfaces and mount points (tmpfs included), with configured-but-absent devices shown as
"--"; ISO 9660 mounts leave the automatic selection.

**Architecture:** Configuration keys are added to `PanelConfig` (still `configVersion=1`:
the keys are additive and unreleased). The UI gains a per-panel chart height and a unitless
number format. Monitors gain explicit selections (`HwmonMonitor::enableId`, `NetMonitor` /
`FilesystemMonitor` name lists) and the layout builder maps the configuration onto them.

**Tech Stack:** C++20, Qt 6 (Core, Widgets), Qt Test, CMake presets (outputs under
`/tmp/qkrellm`).

**Spec:** `docs/superpowers/specs/2026-11-30-m3-config-and-themes-design.md` (sections 1
"maintainer's setup", 6.1, 6.3, 6.7, 7; section 8 step 2). Slice 1 plan:
`docs/superpowers/plans/2026-11-30-m3-slice1-config-and-layout.md`.

## Global Constraints

- Qt ≥ 6.5; Qt Core/Gui/Widgets only; `core` uses QtCore only; no new dependencies.
- Default configuration must reproduce today's window (except ISO 9660 mounts, which leave
  the automatic `fs` selection) and keep the budget: ≤ 2 ‰ idle CPU, ≤ 16 MiB private,
  ≤ 150 ms startup. The maintainer's configuration (20 per-CPU charts) is measured and
  recorded, not required to fit 2 ‰.
- No heap allocation per tick in sampling or `MainWindow::refresh`, with one documented
  exception: while a configured hwmon sensor is missing, rediscovery (allocating) runs at most
  every `HwmonMonitor::kRetryTicks` = 30 ticks.
- Invalid values → default + one warning; never fail startup; unknown keys ignored.
- Device ids are stable across boots: hwmon `<chip>.<device or hwmonN>.<temp|fan><channel>`
  (today's metric id without `hwmon.`), interfaces by name, mounts by mount point.
- A configured device that is absent shows "--" (no value pushed, or NaN), never another
  device's data — in particular never the usage of the filesystem under an unmounted mount
  point.
- Builds/tests only under `/tmp/qkrellm`; English code and docs; after each task
  `ctest --preset dev` is green.

## Review Focus

1. `chartHeight=abc`, `chartHeight=0`, `chartHeight=9999` → theme default + warning, never a
   0-px or giant chart — Task 1 test.
2. Repeated or empty names in device lists (`mounts=/tmp,,/tmp`) → deduplicated, empty
   skipped, one warning per repeat — Task 1 test.
3. A configured mount point that is not mounted (plain directory) shows "--", not the
   usage of `/` underneath — Task 5 test.
4. A configured interface that never appears shows "--" (no pushes), not a flat 0 chart —
   Task 4 test.
5. Config-built layouts (per-CPU, selections, absent devices) keep `MainWindow::refresh`
   and sampling allocation-free — Task 6 test.

---

### Task 1: Configuration keys for panel options and device lists (core)

**Files:**
- Modify: `src/core/config.h`, `src/core/config.cpp`
- Test: `tests/unit/tst_config.cpp`

**Interfaces:**
- Consumes: slice 1 `Config`, `PanelKind`, `loadConfig`, `saveConfig`.
- Produces (`core/config.h`):
  ```cpp
  inline constexpr int kMinChartHeight = 4;
  inline constexpr int kMaxChartHeight = 200;
  struct PanelConfig {
      bool enabled = true;
      bool chart = true;                 // cpu, mem, swap, disk, net, sensors (CPU temp chart)
      std::optional<int> chartHeight;    // same kinds; nullopt = theme default
      bool showTotal = true;             // mem, swap: "7.1G/62G" vs "7.1G"
      bool aggregate = true;             // cpu: the "CPU" chart
      bool perCpu = false;               // cpu: one chart per logical CPU
      bool fanUnit = true;               // sensors: "5300rpm" vs "5300"
      std::vector<std::string> devices;  // net/fs/sensors selection; empty = automatic
  };
  /// File key of `kind`'s device list: "interfaces" (net), "mounts" (fs), "show"
  /// (sensors); empty for other kinds.
  [[nodiscard]] std::string_view devicesKey(PanelKind kind);
  ```
- File keys per section (only these are read and written; others ignored):
  `cpu`: `aggregate, perCpu, chart, chartHeight`; `mem`/`swap`: `showTotal, chart,
  chartHeight`; `disk`: `chart, chartHeight`; `net`: `interfaces, chart, chartHeight`;
  `fs`: `mounts`; `sensors`: `show, chart, chartHeight, fanUnit`. `saveConfig` writes
  `chartHeight` only when set and a device list only when non-empty.

- [ ] **Step 1: Write the failing tests** in `tst_config.cpp`:
  - `panelOptionsRoundTrip`: set every option above on its kinds (cpu `perCpu=true,
    aggregate=false, chartHeight=10`; mem `showTotal=false, chart=false`; sensors
    `fanUnit=false, show={"acpitz.thermal_zone0.temp1","coretemp.coretemp.0.temp3"}`; fs
    `mounts={"/tmp","/var/tmp/portage"}`; net `interfaces={"wlan0"}`; disk `chartHeight=15`),
    save, load → equal, no warnings.
  - `defaultsForNewKeys`: an existing slice-1 file (`order`, `enabled` only) → every new
    option at its default above, no warnings.
  - `badChartHeights`: `chartHeight=abc`, `=0`, `=9999` on cpu/mem/disk → nullopt and 3
    warnings; `=4` and `=200` accepted.
  - `deviceListsCleanedUp`: `[fs] mounts=/tmp,,/tmp, /var/tmp/portage` → `{"/tmp",
    "/var/tmp/portage"}`, 1 warning (repeat); a quoted single string is split as for `order`.
  - `devicesKeyNames`: `devicesKey(Net) == "interfaces"`, `Fs → "mounts"`,
    `Sensors → "show"`, `Cpu → ""`.

- [ ] **Step 2: Run to verify they fail**
  Run: `cmake --build --preset dev 2>&1 | grep -m3 error`
  Expected: errors for missing `PanelConfig` members / `devicesKey`.

- [ ] **Step 3: Implement** the fields, `devicesKey`, a per-kind table of applicable keys
  used by both load and save, `parseBool` reuse, integer parsing with range check, and list
  parsing shared with `order` (split a single string on commas, trim, skip empty,
  deduplicate with a warning).

- [ ] **Step 4: Run to verify they pass**
  Run: `cmake --build --preset dev && ctest --preset dev --output-on-failure`
  Expected: `100% tests passed`.

- [ ] **Step 5: Commit** `feat(core): panel options and device lists in the configuration`

### Task 2: Chart height per panel, unitless numbers; mem/swap/disk options in the layout

**Files:**
- Modify: `src/ui/panel.h/.cpp`, `src/ui/chartwidget.h/.cpp`, `src/ui/textformat.h/.cpp`,
  `src/ui/mainwindow.h/.cpp`, `src/app/layout.cpp`
- Test: `tests/unit/tst_panels.cpp`, `tests/unit/tst_layout.cpp`

**Interfaces:**
- Consumes: Task 1 `PanelConfig` (`chart`, `chartHeight`, `showTotal`).
- Produces:
  - `PanelSpec::chartHeight` (`int`, 0 = `Theme::chartHeight`), passed to a new last
    `ChartWidget` constructor parameter `int height = 0`; `ChartWidget::sizeHint()` and
    `minimumSizeHint()` use it.
  - `ValueFormat::Number` and `QStringView formatNumber(TextBuffer&, std::optional<float>)`
    → rounded integer ("5300"), "--" when missing/NaN.
  - `const std::vector<Panel*>& MainWindow::panels() const`; `ChartWidget* Panel::chart()`
    exists already; new `bool Panel::showsTotal() const` (true when a total metric is set).
  - Layout: `mem`/`swap` honour `chart`, `chartHeight`, `showTotal`; `disk` honours `chart`,
    `chartHeight`.

- [ ] **Step 1: Write the failing tests**
  - `tst_panels::chartHeightFromSpec`: a panel with `.chartHeight = 10` has
    `sizeHint().height() == headerHeight + 10` (header height = a header-only panel's
    `sizeHint().height()`); with 0 it uses `theme.chartHeight`.
  - `tst_panels::formatsNumber`: 5300.4F → "5300", 0.5F → "1" (round half away from zero),
    `nullopt` and NaN → "--".
  - `tst_layout::memOptions`: only `mem` enabled with `chart=false, showTotal=false` → one
    panel, `chart() == nullptr`, `!showsTotal()`; with `chartHeight=12` and chart on →
    `chart()->sizeHint().height() == 12`.
  - `tst_layout::diskWithoutChart`: `disk` `chart=false` → if a disk panel is built, its
    `chart()` is null.

- [ ] **Step 2: Run to verify they fail** (compile errors for the new members).

- [ ] **Step 3: Implement** as in Interfaces.

- [ ] **Step 4: Run** `ctest --preset dev --output-on-failure` → `100% tests passed`.

- [ ] **Step 5: Commit** `feat(ui): per-panel chart height and unitless numbers; mem/swap/disk options`

### Task 3: Per-CPU charts

**Files:**
- Modify: `src/core/monitors/cpumonitor.h/.cpp`, `src/app/layout.cpp`
- Test: `tests/unit/tst_sampling.cpp`, `tests/unit/tst_layout.cpp`

**Interfaces:**
- Consumes: Task 1 `aggregate`, `perCpu`, `chart`, `chartHeight`; Task 2 `chartHeight` in
  `PanelSpec`.
- Produces: `MetricHandle CpuMonitor::cpuUser(std::size_t i) const`,
  `MetricHandle CpuMonitor::cpuSystem(std::size_t i) const` (metric ids `cpu<N>.user`,
  `cpu<N>.system`, Fraction). Layout `cpu`: the aggregate panel when `aggregate`, then one
  panel per CPU labelled `CPU<N>` (N from `/proc/stat`) when `perCpu`, each with value
  `cpu<N>.busy`, series system + user as the aggregate, `chart`/`chartHeight` applied to
  all.

- [ ] **Step 1: Write the failing tests**
  - `tst_sampling::cpuMonitorPerCpuUserSystem`: with the `stat` / `stat.1s` fixtures (as
    the existing CPU test does), for each CPU `user + system <= busy + 1e-6` and
    `registry.info(cpuUser(0)).id == "cpu0.user"`.
  - `tst_layout::perCpuCharts`: only `cpu` with `aggregate=false, perCpu=true,
    chartHeight=10` → `panelCount ==` the number of `cpu<N>` lines in `/proc/stat`, every
    panel's `chart()->sizeHint().height() == 10`; with `aggregate=true` → one more.

- [ ] **Step 2: Run to verify they fail.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest --preset dev --output-on-failure` → `100% tests passed`.
- [ ] **Step 5: Commit** `feat(cpu): per-CPU charts`

### Task 4: Sensor and interface selection, absent devices

**Files:**
- Modify: `src/core/monitors/hwmonmonitor.h/.cpp`, `src/core/monitors/netmonitor.h/.cpp`,
  `src/app/layout.cpp`
- Test: `tests/unit/tst_sampling.cpp`, `tests/unit/tst_layout.cpp`

**Interfaces:**
- Consumes: Task 1 `devices`, `chart`, `chartHeight`, `fanUnit`; Task 2
  `ValueFormat::Number`.
- Produces:
  - `std::string HwmonMonitor::rowLabel(std::size_t index, bool chipShared) const` — label
    for a header-only row (see the label rule below).
  - `std::string HwmonMonitor::sensorId(std::size_t index) const` — e.g.
    `"acpitz.thermal_zone0.temp1"`.
  - `std::optional<MetricHandle> HwmonMonitor::enableId(std::string_view id)` — enables a
    discovered sensor by id, or registers `"hwmon." + id` for one not present (label = the
    id's chip part) and resolves it later: while any enabled id is unresolved, every
    `static constexpr int kRetryTicks = 30` ticks `sample()` re-runs discovery and opens the
    newly found ones. Malformed ids (not three dot-separated parts, kind not `temp`/`fan`)
    → `std::nullopt`.
  - `NetMonitor(MetricRegistry&, std::vector<std::string> interfaces = {},
    const char* path = "/proc/net/dev", const char* sysClassNet = "/sys/class/net")` —
    **parameter order changes**; update every caller. Non-empty list: exactly these
    interfaces in this order; one never seen pushes nothing (header "--", empty chart);
    one that disappears after being seen keeps today's behaviour (0).
  - Layout `sensors`: `devices` empty → today's `defaultSelection()`; else those ids in order
    via `enableId`. The CPU temperature gets its chart only when `chart` (height
    `chartHeight`); fans use `ValueFormat::Number` when `!fanUnit`. Labels: today's (chip
    display name for temperatures, the sensor label for fans), except that when two or more
    shown temperatures share a chip, each shows its own sensor label ("Core 1", "Core 9")
    so rows stay distinguishable; absent ids use the id's chip part. Layout `net`:
    `devices` → `interfaces`; `chart`, `chartHeight`.

- [ ] **Step 1: Write the failing tests**
  - `tst_sampling::hwmonSensorIds`: 20cpu fixture → `sensorId(0) ==
    "acpitz.thermal_zone0.temp1"`, `sensorId(7) == "coretemp.coretemp.0.temp1"`;
    `enableId("coretemp.coretemp.0.temp1")` returns the same handle as `enable(7)`;
    `enableId("bad")`, `enableId("a.b.volt1")` → nullopt.
  - `tst_sampling::hwmonAbsentSensorAppears`: temp tree with `hwmon0` (`name`=chipA,
    `temp1_input`); `enableId("chipB.hwmon1.temp1")` → handle, history empty after
    `kRetryTicks` samples; then create `hwmon1/name`=chipB and `temp1_input`=`42000`;
    after `kRetryTicks` more samples `latest() == 42.0F`.
  - `tst_sampling::netMonitorExplicitInterfaces`: fixture `net/dev` with `{"wlan0","usb0"}`
    → 2 interfaces in that order; after `sampleAt(+2 s)` wlan0 has 1 point, usb0's history is
    empty.
  - `tst_layout::sensorOptions`: `sensors` `chart=false` → no built panel has a chart;
    `show={"missing.hwmon99.temp1"}` → one panel.
  - `tst_layout`-level label rule is unit-tested in core instead (window panels have no label
    accessor): `tst_sampling::hwmonLabelsForSharedChips` checks a helper
    `std::string HwmonMonitor::rowLabel(std::size_t index, bool chipShared) const` returns
    the chip display name, or the sensor label when `chipShared`.

- [ ] **Step 2: Run to verify they fail.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest --preset dev --output-on-failure` → `100% tests passed`.
- [ ] **Step 5: Commit** `feat(sensors,net): select sensors and interfaces; absent devices`

### Task 5: Mount point selection, unmounted points, ISO 9660 default

**Files:**
- Modify: `src/core/monitors/filesystemmonitor.h/.cpp`, `src/sensors/mounts.h/.cpp`,
  `src/app/layout.cpp`
- Test: `tests/unit/tst_sampling.cpp`, `tests/unit/tst_mounts.cpp`

**Interfaces:**
- Consumes: Task 1 `devices` for `fs`.
- Produces:
  - `FilesystemMonitor(MetricRegistry&, std::vector<std::string> mountPoints = {},
    const std::string& mountsPath = "/proc/self/mounts", StatFn stat = {},
    MountedFn mounted = {})` with
    `using MountedFn = std::function<bool(const std::string& path)>;` and
    `static bool isMountPoint(const std::string& path)` (the default: `/` or `stat(path)`'s
    `st_dev` differs from `stat(path + "/..")`'s). Non-empty list: exactly these mount
    points (any filesystem, tmpfs included); a point that is not mounted pushes NaN to its
    three metrics (header "--"). Empty list: today's automatic selection.
  - `selectDiskMounts` also skips `fsType == "iso9660"`.

- [ ] **Step 1: Write the failing tests**
  - `tst_mounts::selectsEachDeviceOnce` gains `/dev/sr0 /media/cd iso9660 ro 0 0` → skipped;
    `parsesLiveSessionFixture` now expects `disks.empty()` (the Ventoy ISO is no longer
    shown).
  - `tst_sampling::filesystemExplicitMounts`: `mountPoints={"/a","/b"}` with a fake
    `StatFn` (fixed usage) and `MountedFn` true for `/a` only → after `sample()`, `/a` used
    is the fake value and `/b`'s latest is NaN; the order of `mounts()` is `/a, /b`.
  - `tst_sampling::realMountCheck`: `isMountPoint("/")` and `isMountPoint("/proc")` true;
    `isMountPoint(<a QTemporaryDir path>)` false.

- [ ] **Step 2: Run to verify they fail.**
- [ ] **Step 3: Implement** (parent path strings built once at construction; the check
  runs every `kPeriodTicks` with the statvfs, two `stat` calls per point, no allocation).
- [ ] **Step 4: Run** `ctest --preset dev --output-on-failure` → `100% tests passed`.
- [ ] **Step 5: Commit** `feat(fs): choose mount points; unmounted shows --; skip ISO 9660`

### Task 6: Allocation checks, budget, docs

**Files:**
- Modify: `tests/unit/tst_layout.cpp`, `tests/unit/CMakeLists.txt` (`tst_layout`
  `ENABLE_EXPORTS ON`), `benchmarks/measure.sh`, `docs/configuration.md`,
  `docs/resource-budget.md`, `docs/roadmap.md`, `CHANGELOG.md`
- Create: `docs/examples/qkrellm-maintainer.conf`

**Interfaces:**
- Consumes: everything above; `tests/unit/allocprobe.h`.
- Produces: `measure.sh --config PATH` (passed to the binary only when given).

- [ ] **Step 1: Write the failing test** `tst_layout::configBuiltLayoutDoesNotAllocate`:
  build from a config with cpu `perCpu=true, chartHeight=10`, sensors
  `show={"acpitz.thermal_zone0.temp1","missing.hwmon99.temp1"}`, fs `mounts={"/","/nonexistent-qk"}`,
  net `interfaces={"lo","nonexistent0"}`, mem `chart=false, showTotal=false`; warm up 2
  sampler ticks + refreshes, then with `AllocProbe` over 20 × (`sampler.tick()`,
  `window.refresh()`) (window hidden) → `calls == 0`. (The missing hwmon id retries every
  30 ticks: keep the window at 20 ticks after warm-up and document why.) Skip when
  `!AllocProbe::kAvailable`.
- [ ] **Step 2: Run** — fails to link/compile until `ENABLE_EXPORTS` and the include are
  added; then fix any allocation it finds (ledger each).
- [ ] **Step 3: Write `docs/examples/qkrellm-maintainer.conf`** (the setup in spec §1:
  per-CPU 10 px without aggregate, sensors `show` = acpitz zone0 + coretemp Core 1/Core 9
  ids from this laptop, `chart=false`, `fanUnit=false`; disk `chartHeight=15`; net `wlan0`;
  mem `showTotal=false, chart=false`; fs `/tmp, /var/tmp/portage`; wifi stays disabled) and
  document every new key in `docs/configuration.md`.
- [ ] **Step 4: Verify the budget**: `ctest --preset dev|asan|release`, `scripts/lint.sh`,
  `QT_QPA_PLATFORM=xcb benchmarks/measure.sh --check --runs 5 --seconds 40` (default config,
  `budget: OK`), then `QT_QPA_PLATFORM=xcb benchmarks/measure.sh --runs 5 --seconds 40
  --config docs/examples/qkrellm-maintainer.conf` → record both in
  `docs/resource-budget.md` (maintainer's: reference only). Screenshot of the maintainer
  configuration (xvfb, as in slice 1) to check it looks right.
- [ ] **Step 5: Update** roadmap (slice 2 done; Next steps → slice 3) and CHANGELOG.
- [ ] **Step 6: Commit** `test,docs: allocation check of config-built layouts; slice 2 docs and budget`
