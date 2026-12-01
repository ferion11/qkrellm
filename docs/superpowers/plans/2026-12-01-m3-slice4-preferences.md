# M3 slice 4 — Preferences window with Apply Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A "Preferences…" entry in the window and tray menus opens a dialog that edits every
option of `qkrellm.conf` so far (order, enabled, panel options, device lists with labels,
window options); OK/Apply save the file and rebuild the panels without restarting.

**Architecture:** An `AppSession` (app) owns the configuration, sampler monitors, the main
window's panels, the menu and the tray, and `apply(Config)` rebuilds them. The metric
registry is kept across Apply: `MetricRegistry::add` returns the existing handle for a known
id, so rebuilt monitors keep their chart history. A `DeviceCatalog` (core, QtCore only) lists
what can be selected. `PreferencesDialog` (ui) edits a `Config` copy and emits it.

**Tech Stack:** C++20, Qt 6 Widgets (QDialog, QListWidget, QStackedWidget, QTableWidget,
QCheckBox, QSpinBox, QLineEdit), Qt Test, CMake presets (outputs under `/tmp/qkrellm`).

**Spec:** `docs/superpowers/specs/2026-11-30-m3-config-and-themes-design.md` (6.2, 6.3, 6.6,
6.11; section 8 step 4). Earlier plans: slices 1–3 in `docs/superpowers/plans/`.

## Global Constraints

- Qt ≥ 6.5; Qt Core/Gui/Widgets only; `core` QtCore only.
- The dialog exists only while open (created on demand, `WA_DeleteOnClose`); the default path
  (startup, idle) must not change: no Qt font database before first paint (`tst_bitmaptext`),
  budget unchanged. Opening it costs ~120 ms and ~10 MiB private that may stay (accepted by
  the maintainer); measure and record.
- `saveConfig` must refuse (return false, write nothing) when the file exists but QSettings
  could not parse it, as it already does for a newer `configVersion`; the dialog then shows
  the reason and the running layout stays as it was.
- `buildLayout` builds each kind at most once, whatever `Config::order` holds.
- Apply keeps chart history (registry kept; spec 6.3 allowed losing it — this is better) and
  the window's position; only the panels, monitors, window flags and tray change.
- Theme, font and clock-format options are slice 5; WiFi slice 6: not in this dialog yet.
- No allocation per tick, also after any number of Applies.
- Builds/tests only under `/tmp/qkrellm`; English code and UI text.

## Review Focus

1. Apply when the file on disk is unparsable or from a newer qkrellm → message box with the
   reason, file untouched, layout unchanged — Task 1 and Task 5 tests.
2. Apply 10 times → monitor and panel counts equal to one build; ticks after it allocate
   nothing; registry grows only by new metric ids — Task 2 test.
3. Toggling decorations / always-on-top / tray at runtime → the window stays shown at the
   same position; Quit still reachable — Task 2 test.
4. "Preferences…" twice → the same dialog raised, not a second one; Cancel → no write, no
   rebuild — Task 5 test.
5. A configured device missing from the catalog (sensor not loaded, mount not mounted) stays
   in the dialog's list, marked "(not present)", so OK does not drop it — Task 4 test.

---

### Task 1: Core prerequisites

**Files:** `src/core/config.cpp`, `src/core/sampler.h/.cpp`, `src/app/layout.cpp`; tests
`tests/unit/tst_config.cpp`, `tests/unit/tst_sampling.cpp`, `tests/unit/tst_layout.cpp`.

**Interfaces:**
- `void Sampler::clearMonitors();` — removes every monitor (setup time; call while stopped).
- `saveConfig`: also false when `QFileInfo(fileName).exists()` and `settings.status() ==
  QSettings::FormatError`.
- `buildLayout`: skips a kind already built in this call.

- [ ] **Step 1: Failing tests**: `tst_config::saveRefusesUnparsableFile` (file `"[swap\n"`,
  `saveConfig` → false, bytes unchanged); `tst_sampling::clearMonitorsDestroysThem` (a test
  monitor whose destructor sets a flag: after `clearMonitors()` the flag is set, and a
  following `tick()` still emits `sampled` without touching it); `tst_layout::eachKindOnce` (order `{Uptime, Uptime,
  Cpu}` + the rest → `built` contains Uptime once).
- [ ] **Step 2: Run** → compile error / failures.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest --preset dev --output-on-failure` → pass.
- [ ] **Step 5: Commit** `feat(core): clearMonitors; refuse to overwrite an unparsable config; each kind once`

### Task 2: `AppSession` — build, apply, tray and window flags at runtime

**Files:** Create `src/app/session.h/.cpp` (in `qkrellm_app`); modify
`src/ui/mainwindow.h/.cpp` (`clearPanels`), `src/app/windowsetup.h/.cpp` (menu callback),
`src/app/main.cpp`; test `tests/unit/tst_session.cpp` (`ENABLE_EXPORTS ON`, allocprobe).

**Interfaces:**
- `void ui::MainWindow::clearPanels();` — deletes every panel (setup time).
- `QMenu* createAppMenu(QWidget* parent, std::function<void()> onPreferences);` — actions
  "Preferences…" (when `onPreferences` is set) then "Quit".
- ```cpp
  class AppSession final : public QObject {
  public:
      AppSession(core::Config config, QString configPath);
      [[nodiscard]] ui::MainWindow& window();
      [[nodiscard]] const core::Config& config() const;
      [[nodiscard]] core::Sampler& sampler();
      [[nodiscard]] core::MetricRegistry& registry();
      [[nodiscard]] const QString& configPath() const;
      [[nodiscard]] QSystemTrayIcon* tray() const;   // nullptr when off
      /// Rebuilds panels/monitors, re-applies window flags (re-shows the window at the same
      /// position if it was visible) and adds/removes the tray. Does not write the file.
      void apply(core::Config config);
  signals:
      void preferencesRequested();                   // from the menus
  };
  ```
  `main.cpp` keeps CLI, position restore/save and `--exit-after-first-paint`, and delegates the
  rest to `AppSession`.

- [ ] **Step 1: Failing tests** in `tst_session.cpp` (offscreen, real /proc):
  - `applyRebuildsPanels`: default config → N panels; apply with only `cpu, uptime` enabled →
    2 panels; apply default again → N.
  - `applyKeepsHistory`: tick 3×, apply the same config, the CPU panel's busy metric history
    still has 3 points (same handle via `registry().find("cpu.busy")`).
  - `applyManyTimesDoesNotGrow`: 10 applies of the same config → `window().panels().size()`
    and `registry().size()` equal to after the first build; then `AllocProbe` over 10 ×
    (`sampler().tick()`, `window().refresh()`) → 0 calls.
  - `windowOptionsAtRuntime`: window shown at (50, 60); apply `decorations=false,
    alwaysOnTop=true` → still visible, `pos()` unchanged, flags contain Frameless and
    StaysOnTop, `WA_QuitOnClose` set.
  - `trayAtRuntime`: apply `trayIcon=true` → `tray() != nullptr`; apply false → nullptr.
  - `menuHasPreferences`: the window's actions contain "Preferences…" and "Quit"; triggering
    "Preferences…" emits `preferencesRequested`.
- [ ] **Step 2: Run** → compile errors.
- [ ] **Step 3: Implement** (`apply`: `sampler.stop()`, `clearMonitors()`, `clearPanels()`,
  `buildLayout`, flags via `applyWindowOptions` + `show()` if it was visible + `move(old)`,
  tray create/delete, `sampler.start()` if it was running).
- [ ] **Step 4: Run** `ctest --preset dev --output-on-failure` → pass; the app still starts
  and looks as before (screenshot as in slice 1).
- [ ] **Step 5: Commit** `feat(app): AppSession with apply (rebuild without restart)`

### Task 3: Device catalog (core)

**Files:** Create `src/core/devicecatalog.h/.cpp`; test `tests/unit/tst_devicecatalog.cpp`.

**Interfaces:**
```cpp
struct DeviceCatalog {
    struct Sensor { std::string id; std::string chip; std::string label; bool temperature; };
    struct Mount { std::string mountPoint; std::string fsType; };
    std::vector<Sensor> sensors;          // every hwmon temp/fan input, discovery order
    std::vector<Mount> mounts;            // every real mount (not proc/sys/cgroup/... pseudo fs)
    std::vector<std::string> interfaces;  // /sys/class/net names, sorted, "lo" excluded
};
DeviceCatalog discoverDevices(const std::string& hwmonRoot = "/sys/class/hwmon",
                              const std::string& mountsPath = "/proc/self/mounts",
                              const std::string& sysClassNet = "/sys/class/net");
```
Pseudo filesystems excluded from `mounts`: proc, sysfs, devtmpfs, devpts, cgroup, cgroup2,
securityfs, pstore, bpf, debugfs, tracefs, configfs, fusectl, mqueue, hugetlbfs,
binfmt_misc, autofs, efivarfs, rpc_pipefs, nsfs (tmpfs and the rest are kept).

- [ ] **Step 1: Failing tests**: on the `linux-6.18-x86_64-20cpu` fixtures — sensors include
  `acpitz.thermal_zone0.temp1` (chip "acpitz", temperature) and the fans; mounts from that
  fixture's mounts file contain `/`, `/home`, `/tmp` (tmpfs) and not `/proc`; interfaces from
  a temp dir with `lo`, `wlan0`, `eth0` → `{"eth0", "wlan0"}`.
- [ ] **Step 2–4:** run (fail), implement (reuse `discoverHwmon`, `parseMounts`, the sensor-id
  rule now in `HwmonMonitor` — move it to a free function `sensors::hwmonSensorId` in
  `sensors/hwmon.h` and use it in both), run (pass).
- [ ] **Step 5: Commit** `feat(core): device catalog for the preferences`

### Task 4: `PreferencesDialog` (ui)

**Files:** Create `src/ui/preferencesdialog.h/.cpp`; test `tests/unit/tst_preferences.cpp`.

**Interfaces:**
```cpp
class PreferencesDialog final : public QDialog {
public:
    PreferencesDialog(core::Config config, core::DeviceCatalog catalog, QWidget* parent = nullptr);
    [[nodiscard]] core::Config config() const;  // the edited copy
signals:
    void applyRequested(const core::Config& config);  // Apply and OK
};
```
- Left: a `QListWidget` of pages; right: a `QStackedWidget`. Buttons: OK, Apply, Cancel
  (`QDialogButtonBox`). OK = applyRequested + accept; Cancel = reject.
- Pages and widget `objectName`s (tests find widgets by name):
  - **General**: `order` (QListWidget, one checkable item per kind = enabled, with "Up"/"Down"
    buttons `orderUp`/`orderDown`); `decorations`, `skipTaskbar`, `alwaysOnTop`, `trayIcon`
    (QCheckBox).
  - **CPU**: `cpu.aggregate`, `cpu.perCpu`, `cpu.chart` (QCheckBox), `cpu.chartHeight`
    (QSpinBox 0 = theme default, else 4–200), `cpu.label` (QLineEdit, placeholder = default).
  - **Memory**, **Swap**: `<kind>.showTotal`, `.chart`, `.chartHeight`, `.label`.
  - **Disk**: `.chart`, `.chartHeight`, `.label`. **Load**, **Uptime**: `.label`.
  - **Network**, **Filesystems**, **Sensors**: `<kind>.automatic` (QCheckBox: empty list) and
    `<kind>.devices` (QTableWidget: columns Show (checkable), Name, Label (editable), with
    `<kind>.up`/`<kind>.down`); rows = configured devices first (in order, missing ones with
    " (not present)" appended to the name cell), then the catalog's other devices unchecked.
    Sensors rows show the chip and sensor label in the Name cell, the id as tooltip. Network
    also `net.chart`, `net.chartHeight`; Sensors `sensors.chart`, `sensors.chartHeight`,
    `sensors.fanUnit`.
- [ ] **Step 1: Failing tests** (offscreen): `unchangedRoundTrip` (default config and the
  maintainer example loaded from `docs/examples/qkrellm-maintainer.conf` → `config()` equal
  to the input); `editsOptions` (toggle `cpu.perCpu`, set `cpu.chartHeight` 10, `mem.label`
  "RAM" → reflected in `config()`); `orderAndEnabled` (select uptime, press `orderUp` →
  order changed; uncheck swap → disabled); `deviceTable` (sensors: uncheck automatic, check
  two catalog rows, set a label → `devices`/`labels` in table order; a configured id absent
  from the catalog stays with "(not present)" and is kept); `applySignal` (QSignalSpy on
  `applyRequested` after clicking Apply → 1 with the edited config; Cancel → 0).
- [ ] **Step 2–4:** run (fail), implement, run (pass).
- [ ] **Step 5: Commit** `feat(ui): preferences dialog`

### Task 5: Wiring, errors, docs, budget

**Files:** `src/app/session.cpp` (or `main.cpp`), `docs/configuration.md`, `docs/roadmap.md`,
`docs/resource-budget.md`, `CHANGELOG.md`, spec 6.3 (history kept); test
`tests/unit/tst_session.cpp`.

**Interfaces:** `void AppSession::openPreferences();` — one instance (raise if open), built
from `discoverDevices()`; on `applyRequested`: `saveConfig` to `configPath()`; on failure a
`QMessageBox::warning` with the reason (unparsable / newer version / cannot write) and no
apply; on success `apply(config)`.
- [ ] **Step 1: Failing tests**: `preferencesSingleInstance` (two `openPreferences()` → one
  `PreferencesDialog` child); `applySavesAndRebuilds` (temp config path; emit
  `applyRequested` with cpu-only → file contains `[clock]`… `enabled=false`, panels = 1);
  `applyRefusesUnparsable` (file `"[swap\n"` → no rebuild, file unchanged; the message box is
  shown non-modally in tests via an injectable `std::function<void(QString)> showError`).
- [ ] **Step 2–4:** run (fail), implement, run (pass).
- [ ] **Step 5: Verify**: `ctest --preset dev|asan|release`, `dev-clang`, `scripts/lint.sh`;
  `measure.sh --check` (default, xcb 5 × 40 s) → OK; private memory before/after opening the
  dialog once (manual: open, close, read `Private_Dirty`), recorded; screenshot of the dialog
  pages under xvfb for the maintainer.
- [ ] **Step 6: Commit** `feat(app): Preferences… in the menus; save and apply; docs`
