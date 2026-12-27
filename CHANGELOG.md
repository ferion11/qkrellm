# Changelog

All notable changes to this project are documented here. Format:
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versioning:
[SemVer](https://semver.org/) for the application. The plugin ABI has its own version
(`QK_ABI_VERSION_MAJOR.MINOR`), reported in a separate "Plugin ABI" subsection.

## [Unreleased]

## [0.9.3] - 2026-12-27

### Added
- Build option `QKRELLM_WAYLAND` (off by default, needs LayerShellQt; USE flag `wayland` in the
  live ebuild): with both options on and no window decorations, qkrellm is a native Wayland
  panel (wlr-layer-shell) on compositors that support it, such as fluxland, instead of going
  through XWayland. It is on every workspace, moves by dragging and remembers its position.

### Fixed
- "Keep out of the taskbar" and "Always on top" work in Wayland sessions: Wayland has no
  request for either, so with one of them on qkrellm starts through XWayland, when there is one
  and `QT_QPA_PLATFORM` allows `xcb`. The window position is remembered there too. The
  compositor has to honour these requests of X11 windows; fluxland does after 2.0.3.

## [0.9.2] - 2026-12-25

### Fixed
- The "already running" message of a second launch is always written to stderr. Where Qt is
  built with journald support (Arch Linux, for example) it went to the journal when stderr was
  redirected, so `qkrellm 2>file` said nothing.

## [0.9.1] - 2026-12-25

### Added
- Only one instance by default: starting qkrellm again shows and raises the running window
  instead of opening another one on top of it. `singleInstance=false` (Preferences, General)
  allows several.

### Changed
- The WiFi signal is shown as a percentage ("48%") by default; `[wifi] percent=false`
  (Preferences, WiFi) brings back dBm.
- Used and total are written with spaces, "3.3G / 62G" rather than "3.3G/62G" (memory, swap,
  filesystems). Where that is too wide for the panel the spaces are left out, so the total
  stays visible.

## [0.9.0] - 2026-12-02

First tagged release: an AppImage (x86_64) for daily use. The 0.9.x releases refine it from
that use before 1.0.

### Added
- About window ("About qkrellm…" in the window and tray menus): version (with the commit on
  development builds), Qt and plugin ABI versions, licence and project page.
- Pushing a tag `vX.Y.Z` builds the AppImage `qkrellm-X.Y.Z-x86_64.AppImage` and publishes
  it as a GitHub release with this file's notes (`.github/workflows/release.yml`); the tag
  must match the project version and have a CHANGELOG section.
- Per-plugin build options `QKRELLM_PLUGIN_CPUFREQ`, `QKRELLM_PLUGIN_MOON`,
  `QKRELLM_PLUGIN_PING` and `QKRELLM_INSTALL_EXAMPLES`, and the matching USE flags
  (`cpufreq`, `moon`, `ping`, `examples`) in the live ebuild (`packaging/gentoo`).
- Plugins (M4, ABI still a draft): `[plugins] enabled=` loads `<name>.so` from
  `$QKRELLM_PLUGIN_PATH`, `$XDG_DATA_HOME/qkrellm/plugins` or `<libdir>/qkrellm/plugins`;
  `plugin.<name>` in `order` places its rows. Nothing is loaded by default.
- Plugin options: `[plugin.<name>]` sections, validated against the options the plugin
  declares; every plugin also takes `interval`, `chart`, `chartHeight` and `labels`. In
  Preferences, plugins sit in the panel list (checked = enabled) and get a generated page.
  `cpufreq` option `maximum` (the fastest core instead of the average).
- `moon` plugin: the moon's phase as a picture and its lit part ("Moon  64%"), computed from the
  date; option `southern` for the southern hemisphere view.
- Plugin rows can show pictures (PNG or raw pixels) and text the plugin sets.
- `ping` plugin: round-trip time to configurable hosts (option `hosts`, `timeout`), with
  unprivileged ICMP echo on a thread of its own.
- Slow plugins (`QK_PLUGIN_SLOW`) sample on a thread of their own; Apply keeps a plugin
  running (and its history) unless its own options or its enabled state changed.
- `cpufreq` plugin: average frequency of the P-cores and the E-cores (one "CPU" row on
  other CPUs), with charts.
- Hz and ms value formats ("3.2GHz", "12ms").

### Changed
- Built-in themes are easier to read: labels at ≥ 8:1 and values at ≥ 13:1 contrast
  (dark `text=#eef1f5`, `dimText=#b4bcc8`; light `text=#111417`, `dimText=#3f464d`).
- The continuous AppImage is `qkrellm-git-g<commit>-x86_64.AppImage`, and development
  builds report `X.Y.Z+git.<commit>` (`--version`, About); a release reports `X.Y.Z`.
- Ctrl+Q quits (the Quit menu item's shortcut, also without the menu open).
- Per-CPU histories are registered only when `[cpu] perCpu` is on (~56 KiB less with 20
  CPUs by default); `aggregate=false` with `perCpu=false` is reported (no CPU chart).
- Unknown keys or sections and syntax errors in a `theme.ini` are reported on stderr.
- A plugin picture identical to the one shown is not decoded again.
- ISO 9660 mounts (CDs, live-USB boot media) are no longer shown automatically; an
  automatically chosen mount point that gets unmounted shows "--".
- Network counters come from `/sys/class/net/<if>/statistics` when the host has more than
  twice as many interfaces as are shown (containers, bridges), and interfaces beyond the 64
  that /proc/net/dev parsing keeps are found; otherwise /proc/net/dev as before.
- Charts repaint instead of scrolling with `QWidget::scroll` (same CPU, fewer Qt
  allocations); `RingBuffer::pushes()` removed. Panel headers are formatted once per tick
  and the label is clipped only when it would reach the value.
- sysfs attributes (hwmon, /sys/block, power_supply, net statistics) are read with one
  pread (`ProcFile::Mode::Attribute`); `ProcFile::reopen()`.
- The allocation probe (`tests/unit/allocprobe.h`) interposes malloc/calloc/realloc, so Qt
  and libc allocations count too; it now also covers the UI refresh (`tst_panels`) and
  fixture hwmon/battery trees.
- hwmon read periods come from the fastest of each sensor's last 3 timed reads and are
  re-evaluated (a busy first tick no longer slows the CPU temperature for good); sensors
  have phases, so slow ones are not all read on the same tick.
- Battery: supplies are classified from the static `type`/`scope` attributes and first
  read at the first tick, so no ACPI query runs before the first paint; the monitor is not
  sampled when there is no battery.
- Filesystems: FUSE mounts (fuseblk) are not shown (statvfs could block on the daemon).
- `benchmarks/measure.sh --runs N` (default 3): fresh process per run; reports median CPU
  with min/max and per-run values, checks the median CPU and the maximum private memory;
  results.tsv gains cpu_min, cpu_max, runs and seconds columns.
- Idle CPU budget 1 → 2 ‰ with the default monitor set (ADR 0013, amends 0006);
  `benchmarks/measure.sh` measures CPU exactly from schedstat (clock ticks rounded down had
  hidden overruns). Disks are read from /sys/block/<disk>/stat (`parseBlockStat`); battery
  every 10 s; hwmon inputs slower than 0.5 ms every 30 s.
- `scripts/lint.sh` also lints new, not yet tracked files.
- Default panel width 120 → 70 px (as commonly used with GKrellM); panel text atlases are
  now DejaVu Sans Condensed 9 px (was DejaVu Sans 11 px). A bytes header that does not fit
  ("7.1G/62G") falls back to the used value alone.

### Added
- WiFi panel (`[wifi]`, off by default): signal level in dBm from `/proc/net/wireless`,
  per configured interface (`interfaces=wlan0=wifi`) or the first one listed; "--dBm" when
  not associated, and always on Wi-Fi 7/MLO hardware (wireless extensions no longer report
  it there). Preferences → WiFi lists the wireless interfaces.
- Themes: colours and sizes in a `theme.ini` (no images, ADR 0016), `dark` (default) and
  `light` built in, user themes in `$XDG_DATA_HOME/qkrellm/themes/` (`docs/themes.md`).
- `font=system` (with `fontFamily`, `fontSize`) for the panel text; `bitmap` stays the
  default. Clock `dateFormat`/`timeFormat` (QDateTime-like, allocation-free per tick). All in
  Preferences → General, applied without restarting.
- `[fs] showBytes`: filesystems show the used space in bytes ("1.2G/60G", with `showTotal`)
  instead of a percentage; also in Preferences.
- Host name panel (`[host]`, with `label=`) at the top, before the clock, as in GKrellM.
  `configVersion` 2: a version 1 file's `order` gets `host` at the top when read.
- Preferences window ("Preferences…" in the right-click and tray menus): panel order and
  visibility, per-type options, device selection with labels, window options. OK/Apply
  write `qkrellm.conf` and rebuild the panels without restarting; charts keep their history.
  A file with a syntax error or from a newer qkrellm is never overwritten.
- `[Window]` options: no decorations (move by dragging), out of the taskbar, always on top,
  tray icon (off by default, outside the budget: ADR 0014); a right-click menu with Quit; the
  window position is remembered in `$XDG_STATE_HOME/qkrellm/state.ini`.
- Editable labels: `name=label` items in the `show`, `interfaces` and `mounts` lists and
  `label=` for cpu, load, mem, swap, disk and uptime (default: today's names).
- Configuration options (`docs/configuration.md`, example
  `docs/examples/qkrellm-maintainer.conf`): per-CPU charts (`[cpu] perCpu`, `aggregate`),
  chart on/off and height per type, memory/swap without total, fans without unit, chosen
  sensors (stable ids), interfaces and mount points (tmpfs included). Configured devices that
  are absent show "--" (a missing sensor is looked for every 30 s); a mount point that is not
  mounted never shows the filesystem underneath. `measure.sh --config FILE`.
- Configuration file `qkrellm.conf` (`$XDG_CONFIG_HOME/qkrellm/`, or `--config <path>`):
  panel order and `enabled` per panel type, versioned with migrations; invalid values fall
  back to defaults with a warning, and no file is written by the app yet
  (`docs/configuration.md`). The panels are built by a layout builder from the
  configuration; without a file the window is unchanged.
- Second-machine fixtures (`linux-6.18.18-manjaro-28cpu`): meminfo, loadavg, mounts (live
  USB session) and hwmon (two NVMe, coretemp with a missing channel, amdgpu with an
  unlabelled fan, an NVMe reporting -0.15 °C), with tests.
- Engineering foundation (M0): CMake presets with all outputs in `/tmp/qkrellm`, hello
  window with `--exit-after-first-paint`, Qt Test/ABI/smoke tests, lint stack, resource
  budget tooling and baseline, ADRs 0001–0010, agent instructions, Claude Code skills,
  agents and hooks, GitHub CI, Gentoo live ebuild draft.

### Added
- Bitmap panel text (ADR 0011): `tools/glyphgen` atlas generator, DejaVu Sans atlases
  (ASCII + Latin-1, 1×/2×), `TextRenderer` interface with `BitmapTextRenderer` (default)
  and `SystemFontTextRenderer` (fallback/opt-in). Startup on X11 164 → 44 ms, private
  memory 12.0 → 2.5 MiB.

- `qkrellm_sensors` library (no Qt): `/proc/stat` parser, CPU usage deltas, `ProcFile`
  open-once/`pread` reader; real fixtures; libFuzzer targets for the procstat and atlas
  parsers, `scripts/fuzz.sh`, CI fuzz job.
- Clock, load and uptime (M2): `/proc/loadavg` parser (+ fuzzer), `SystemMonitor`, rows
  "11-23 14:45", "Load 0.63" and "Up 3d 4:05". M2 is complete.
- Filesystem monitor (M2): `/proc/self/mounts` parser (+ fuzzer), local disk mount
  selection (one mount per device, no squashfs), df-like usage from statvfs,
  `FilesystemMonitor` (every 10 s); one "/home 25%" row per filesystem.
- Battery monitor (M2): power_supply uevent parser and `estimateBattery` (+ fuzzer),
  `BatteryMonitor`, "Bat 65% 1:23" row (label "AC" on mains); dynamic panel texts
  (`PanelSpec::labelText` / `valueText`); `tests/fixtures/capture-sys.sh` (was
  capture-hwmon.sh) also captures power_supply.
- Rendering: panel headers repaint only when their text changes; charts skip identical
  frames and otherwise scroll one column (`QWidget::scroll`) instead of redrawing;
  `RingBuffer::pushes()`.
- hwmon monitor (M2): sysfs integer parser (+ fuzzer), hwmon discovery, `HwmonMonitor`
  reading only the sensors shown (slow ones, timed on first read, every 10 s); "Temp" panel with the CPU temperature (coretemp/k10temp/
  zenpower/cpu_thermal) on a fixed 0–100 °C chart, header-only rows for other chips and
  fans; `ChartScale::Fixed` (replaces `Fraction`), "°C"/"rpm" formatters, `MetricUnit::Rpm`,
  `tests/fixtures/capture-sys.sh`; sysfs fixtures kept byte-exact like /proc ones.
- Disk I/O monitor (M2): `/proc/diskstats` parser (+ fuzzer), `DiskMonitor` (whole disks
  backed by a device; per-disk and aggregate read/write bytes/s), aggregate "Disk" panel
  with read + write stacked and autoscaled. `counterRate` moved to `sensors/rate.h`.
- Network monitor (M2): `/proc/net/dev` parser (+ fuzzer), `counterRate`, `NetMonitor`
  (device-backed interfaces, monotonic-clock rates), one panel per interface with rx/tx
  stacked and a power-of-two autoscaled chart labelled with its scale (ADR 0012, accepted);
  `ChartScale`, header labels clipped before the value.
- Memory/swap monitor (M2): `/proc/meminfo` parser and usage derivation (procps-ng 4
  "used"; pre-3.14 fallback), `MemoryMonitor`, fuzzer; "Mem" panel (used + cache stacked,
  "7.0G/62G" header) and a "Swap" panel when swap is configured; `formatBytes` /
  `formatBytesOf` and `ValueFormat` for panel headers.
- Continuous AppImage (x86_64): `scripts/make-appimage.sh` (pinned linuxdeploy + Qt
  plugin) and `.github/workflows/appimage.yml`, which publishes every push to `main` as the
  `continuous-master` pre-release (with zsync update information). Application icon.
- Core sampling: `RingBuffer`, `MetricRegistry`, `Monitor`, single-timer `Sampler`,
  `CpuMonitor` (aggregate and per-CPU usage). The app samples once per second and shows
  current CPU usage; a test proves steady-state sampling performs no heap allocation.
- CPU panel (M1 complete): `ChartWidget` (stacked series, newest sample at the right),
  `Panel` (label + value header), framed panel stack in `MainWindow`, built-in dark
  `Theme`. The startup benchmark now reads the clock after the whole first frame.

### Fixed
- A plugin row whose format changes on Apply shows the new unit and starts a new history
  (the first unit was kept).
- Quitting, or disabling several stuck slow plugins in one Apply, waits about 2 s in all,
  not 2 s each.
- `ping` falls back to a name's other address family (IPv4/IPv6) when the first cannot be
  sent to, and reports host names of 256+ characters instead of dropping them silently.
- `cpufreq` falls back to `scaling_cur_freq` whenever `cpuinfo_avg_freq` cannot be read
  (arm64 idle domains), instead of leaving that CPU out.
- `moon`: `QKRELLM_MOON_TIME=0` means 1970-01-01, not "unset"; frames are read at their size.
- The saved window position is moved fully onto the screen the window overlaps most (it
  could be restored mostly off a smaller screen); `state.ini` is no longer rewritten on
  every start; Wayland platforms other than `wayland` (`wayland-egl`) are recognised.
- Theme names `.` and `..` are refused (they named the themes directory or its parent).
- `skipTaskbar` and `alwaysOnTop` now work on Fluxbox (and other EWMH window managers): the
  window stays a normal one and the states are requested with `_NET_WM_STATE` messages, as
  GKrellM does (ADR 0015).
- Build with Qt 6.5 (minimum): `tst_textatlas` used `QByteArray(std::string)`, which only
  exists in newer Qt. `scripts/check-qt-min.sh` now reproduces the CI minimum-Qt job locally.

### Changed
- Text rendering strategy decided (ADR 0011): panels will use bitmap glyph atlases by
  default; system fonts become opt-in. Investigation numbers in `docs/resource-budget.md`.

### Plugin ABI
- **v1.0 — stable** (ADR 0017): any 1.x plugin loads (structs at least as large as in 1.0;
  newer fields checked with `QK_HAS_FIELD`); 0.x plugins must be rebuilt. `log()` may be
  called from any thread; `set_text`/`set_image_*`: the last call of a round wins, also in
  a failed round; RGBA stride at most 64 KiB, PNG at most 1024 px a side;
  `qk::plugin::makeDescriptor` takes descriptor flags; flag bits 16–31 are advisory
  (ignored when unknown); a 0.x build found first on the search path is skipped in favour
  of a 1.x one. The headers are `GPL-3.0-or-later WITH AdditionRef-qkrellm-plugin-exception`;
  the example plugin is 0BSD.
- v0.5: `QK_FORMAT_TEXT` and `QK_FORMAT_IMAGE` rows (`qk_row_desc.image_width`/
  `image_height`), `qk_host_api.set_text`, `set_image_png`, `set_image_rgba`. Every
  plugin's first round now runs on the first tick. Plugins built against 0.4 must be rebuilt.
- v0.4: descriptor flag `QK_PLUGIN_SLOW` — `sample()` may block and runs on a host thread of
  the plugin's own (values published at the next tick, overdue rounds skipped, destroy waits
  at most 2 s, then the instance is abandoned). Other flag bits are still refused.
- v0.3 (breaking, allowed before the M4 freeze): `qk_option` and
  `qk_plugin_descriptor.options` (an array of pointers, at most `QK_MAX_OPTIONS`) /
  `option_count`; option keys may not start with `qk` (future host keys); `qk_host_api` gains `config_bool`,
  `config_int`, `config_string`, `config_list_count`, `config_list_name`,
  `config_list_label` (valid during `create()`); `qk::plugin::Config` in `plugin.hpp`.
- v0.2 (breaking, allowed before the M4 freeze): `qk_plugin_descriptor` gains
  `description`, `period_ms`, `flags` and `sample()`; `create()` takes a `qk_config`
  (opaque for now); `qk_host_api` gains `add_row`, `push` and `plugin_dir`; `qk_row_desc`
  (with a stable `key`), `qk_format`, `QK_ROW_CHART`. Signatures use fixed-width integers
  instead of enums (`create`/`sample` return `int32_t`, `log` takes a `uint32_t` level);
  layouts pinned for 32- and 64-bit.
- v0.1 draft: `qk_host_api`, `qk_plugin_descriptor`, `qk_plugin_entry`; C example plugin;
  header-only C++ wrapper. Unstable until M4.
