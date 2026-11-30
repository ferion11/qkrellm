# Roadmap and status

This file is the **handoff point between sessions**. Update the checkboxes and the
"Next steps" section at the end of every working session (see `AGENTS.md`).

## M0 — Engineering foundation ✅ (branch `chore/m0-foundation`)

- [x] ADRs 0001–0010, architecture, resource budget, plugin API draft
- [x] AGENTS.md / CLAUDE.md + nested instructions for `include/qkrellm` and `src/sensors`
- [x] CMake + presets (dev, dev-clang, release, asan, coverage, fuzz), outputs in /tmp/qkrellm
- [x] Hello window, `--exit-after-first-paint`, smoke test
- [x] Plugin ABI v0 stub, C example plugin, ABI tests (C11, C++ wrapper, no-Qt check)
- [x] Lint stack: clang-format, clang-tidy, clazy, cppcheck (`scripts/lint.sh`)
- [x] Budget tooling (`benchmarks/measure.sh`) and baseline numbers
- [x] Claude Code: settings, hooks, project skills, project agents
- [x] GitHub: CI workflow, PR/issue templates; CONTRIBUTING, CHANGELOG, SECURITY
- [x] Gentoo live ebuild draft in `packaging/gentoo/`
- [ ] First push + green CI (needs `gh auth login` and maintainer approval)

## M1 — Vertical slice: CPU ✅

- [x] Investigate first-text-draw cost (~120 ms) and private heap (~9.8 MiB): both are
      Qt's font database populated from fontconfig (∝ installed fonts) → ADR 0011
- [x] Bitmap text (ADR 0011): `tools/glyphgen`, committed DejaVu atlases (ASCII + Latin-1,
      1×/2×), `TextRenderer` / `BitmapTextRenderer` / `SystemFontTextRenderer`, MainWindow
      uses it, `tst_bitmaptext` proves the font database stays unpopulated.
      xcb: startup 164 → 44 ms, private 12.0 → 2.5 MiB
- [x] `src/sensors/`: `qkrellm_sensors` target (no Qt); `/proc/stat` parser, CPU usage
      deltas, `ProcFile` reader; fixtures `linux-6.18-x86_64-20cpu` (two snapshots 1 s apart);
      older column layouts (2.4 → 2.6.33) covered by edge-case tests; fuzzers for procstat
      and textatlas; `scripts/fuzz.sh`; CI fuzz job (60 s each)
- [x] Second real /proc/stat fixture: `linux-6.18.18-manjaro-28cpu` (maintainer's machine;
      same 10-column layout — older layouts stay covered by edge-case tests)
- [x] `core`: `RingBuffer`, `MetricRegistry` (handles, no alloc on push), `Monitor`,
      `Sampler` (one coarse QTimer, per-monitor periods), `CpuMonitor` (aggregate busy/user/
      system + per-CPU busy); app samples at 1 Hz and shows "CPU nn%";
      `tst_sampling` proves steady-state ticks allocate nothing (operator-new probe)
- [x] `ui`: `Theme` (built-in dark defaults until M3), `ChartWidget` (stacked series, one
      column per sample, fillRect only), `Panel` (label + value header via `TextRenderer`);
      MainWindow is a framed panel stack; CPU panel shows system + user stacked;
      `tst_panels` checks bar heights pixel-exactly and that the whole window renders without
      populating the font database
- [x] Budget met with the real CPU panel (xcb: 39 ms, 2.7 MiB private, CPU 0 ‰ over 30 s)

## M2 — Built-in monitors ✅

- [x] Memory/swap (`/proc/meminfo`): `sensors/meminfo` (+ fuzzer), `MemoryMonitor`
      (levels pushed at construction), "Mem" panel (used + cache) and "Swap" panel (only
      when swap exists at startup); `formatBytes` ("3.2G") and `ValueFormat` in panel headers;
      fixtures `linux-6.18-x86_64-20cpu` (no swap) and `…-20cpu-swap` (2 GiB swap file)
- [x] Default width 70 px (maintainer's GKrellM width); atlases DejaVu Sans Condensed 9 px;
      bytes header falls back to "used" when "used/total" does not fit
- [x] Network (`/proc/net/dev`), per-interface: `sensors/netdev` (+ fuzzer; it found NUL
      bytes in names), `NetMonitor` (device-backed interfaces chosen at startup, rates from
      the monotonic clock, counter resets → 0), rx + tx stacked charts with power-of-two
      autoscale and scale label (ADR 0012); long labels clipped before the value; fixtures
      from two machines (`linux-6.18-x86_64-20cpu`, `linux-6.18.18-manjaro-28cpu`)
- [x] Disk I/O (`/proc/diskstats`): `sensors/diskstats` (+ fuzzer), `sensors/rate`
      (`counterRate` shared with network), `DiskMonitor` (device-backed whole disks,
      per-disk and aggregate read/write bytes/s), one aggregate "Disk" panel (read + write
      stacked, autoscaled). Per-disk panels come with M3 config. Fixtures from two machines
- [x] hwmon temperatures/fans (`/sys/class/hwmon`): `sensors/hwmon` discovery,
      `sensors/sysfsvalue` (+ fuzzer), `HwmonMonitor` (opt-in `enable()`: only shown sensors
      are read; first read is timed and sensors slower than 100 µs — Asus WMI fans, NVMe —
      are read every 10 s), CPU temperature chart panel
      (fixed 0–100 °C, `ChartScale::Fixed`) + header-only rows for other chips and fans;
      `tests/fixtures/capture-sys.sh`. Voltages left out (battery comes from power_supply)
- [x] Battery (`/sys/class/power_supply`): uevent parser + `estimateBattery` (energy or
      charge family, several batteries, peripheral batteries ignored; + fuzzer),
      `BatteryMonitor` (every 10 s), "Bat 65% 1:23" row whose label turns "AC" on mains;
      `PanelSpec::labelText/valueText` dynamic texts; `tests/fixtures/capture-sys.sh`
- [x] Budget work (ADR 0013, idle CPU ≤ 2 ‰): exact CPU measurement (schedstat), disks via
      /sys/block, hwmon very-slow tier (30 s), header repaint only on text change, charts
      skip identical frames and scroll by one column; `scripts/lint.sh` now lints new
      (untracked) files too
- [x] Filesystems (`statvfs` on `/proc/self/mounts` entries): `sensors/mounts` (parser with
      octal unescaping, disk-mount selection, df-like usage; + fuzzer), `FilesystemMonitor`
      (every 10 s, injectable statvfs), one "/home 25%" row per local disk filesystem
- [x] Clock / uptime / load: `sensors/loadavg` (+ fuzzer), `SystemMonitor` (load every 5 s as
      the kernel does; uptime from CLOCK_BOOTTIME), "11-23 14:45", "Load" and "Up" rows
- [x] Budget met at the end of M2, with little margin (see resource-budget.md)

## M3 — Configuration and themes

- [ ] Config schema + migrations (QSettings INI), preferences dialog
- [ ] Config option to select `SystemFontTextRenderer` (class exists since M1; ADR 0011)
- [ ] Theme format (`theme.ini` + images), loader, 1–2 built-in themes
- [ ] Decide SVG handling without QtSvg

## M4 — Plugin ABI v1

- [ ] `src/pluginhost/`: discovery, dlopen, version checks, fault isolation
- [ ] Metric + panel description in the ABI; host-side rendering
- [ ] Plugin config via host; threading model
- [ ] Header licence decision; freeze v1; `docs/plugin-api.md` complete

## M5 — Polish and 1.0

- [ ] Window behaviour: X11 hints (sticky, skip taskbar, always on top); ADR 0008 for Wayland
- [ ] Single instance, session restore
- [ ] Packaging: .desktop/metainfo validated, ebuild in `danrepo` overlay, release tarballs
- [ ] 1.0.0 release

## Next steps

M2 is complete. Before or during M3:

1. ~~Make `measure.sh` take several runs~~ — done (`--runs`, median checked).
2. ~~Second-machine fixtures~~ — done: `linux-6.18.18-manjaro-28cpu` now has meminfo,
   loadavg, mounts and hwmon (desktop: no power_supply; the battery is covered by the laptop
   only). Captured from a live USB session: `selectDiskMounts` shows only the read-only boot
   medium (`/dev/mapper/ventoy`, iso9660) there — decide in M3 whether to hide read-only
   ISO 9660 mounts.
3. ~~`perf-reviewer` pass over M2~~ — done (verdict: within budget, with nits). Fixed: hwmon
   periods from the fastest of the last 3 timed reads (re-timed, both ways) and phased so
   slow sensors do not stall the GUI thread on the same tick; battery classified from the
   static `type` attribute and first read at tick 1 (no ACPI query before the first paint);
   battery monitor not sampled without a battery; FUSE mounts skipped. Still open:
   - the allocation probe only counts `operator new` and never runs the UI path (Qt itself
     allocates ~300 times per tick in `QWidget::scroll`, `update(rect)`, `setClipRect`; our
     code does not): interpose malloc and add a probe over `MainWindow::refresh` + paint;
   - /proc/net/dev cost grows with every host interface (and >64 are dropped): read
     `/sys/class/net/<if>/statistics/{rx,tx}_bytes` for the shown ones;
   - `ProcFile::read` spends a second pread per file only to see EOF (24 of ~30 syscalls per
     tick); an opt-in single-read mode for sysfs attributes;
   - A/B whether `QWidget::scroll` beats repainting a 70 px chart; headers are formatted
     twice per tick (refresh + paint); `setClipRect` could be skipped when the label fits.
4. Plan M3 (config and themes). Open questions for it: which hwmon sensors/filesystems/
   interfaces to show, per-CPU and per-disk charts, devices appearing after startup, swap
   enabled after startup, date/time format.
