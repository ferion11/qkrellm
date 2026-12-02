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

## M3 — Configuration, preferences, window and themes

Design: `docs/superpowers/specs/2026-11-30-m3-config-and-themes-design.md` (approach A: one
section per panel type). Plans in `docs/superpowers/plans/`.

- [x] 1. Config model + `qkrellm.conf` + migrations + layout builder; `--config`; panel order
      and `enabled` per type (`docs/configuration.md`)
- [x] 2. Per-CPU charts, sensor/interface/mount selection, value options (fan unit, mem
      total, chart on/off and height), absent devices, ISO 9660 default
      (`docs/examples/qkrellm-maintainer.conf`); editable labels (`name=label`, `label=`)
- [x] 3. Window options (no decorations + drag, skip taskbar, always on top, position in
      `state.ini`), window menu, tray icon (off by default, outside the budget: ADR 0014)
- [x] 4. Preferences window with Apply (rebuilds panels, keeps chart history)
- [x] 5. Themes: colours and sizes only (`theme.ini`, ADR 0016), `dark`/`light` built in,
      font option (`SystemFontTextRenderer`), clock formats
- [x] 6. WiFi signal monitor (`/proc/net/wireless`, `[wifi] interfaces`, Preferences page)

## M4 — Plugin ABI v1

Design: `docs/superpowers/specs/2026-12-01-m4-plugin-abi-v1-design.md` (approach A: rows
declared by the plugin, values pushed at its period; in-process; licence: GPL with a plugin
exception). Plans in `docs/superpowers/plans/`.

- [x] 1. ABI v0.2 (rows, push, sample, period), `src/pluginhost/` (loader, monitor
      adapter), `[plugins] enabled` + `plugin.<name>` in `order`, Hz/ms formats, **cpufreq**
- [x] 2. Plugin options (`qk_option`, `qk_config`, `[plugin.<name>]`, host keys interval/
      chart/chartHeight/labels), plugins in the Preferences order list + generated pages
- [x] 3. Slow plugins (own thread, staging), instances kept across Apply, **ping**
- [x] 4. Images (`set_image_png`/`rgba`), text rows (`set_text`), **moon**
- [x] 5. Freeze v1: docs, ADR 0017, plugin licence exception, reviews, AppImage ships the
      plugins (disabled)

M4 follow-ups (not ABI; any of them can be done in a later release):
- ping tries only the first resolved address (no fallback to the other family); its hint
  flag is shared by IPv4/IPv6; names of 256+ characters are dropped silently;
- moon: an existing frame that cannot be decoded leaves the row empty (no drawn fallback);
  frames are read with a 1 MiB buffer; `QKRELLM_MOON_TIME=0` means "unset";
- pictures: up to three copies are kept (staged buffer, published bytes, decoded source);
  re-sending the same picture decodes it again; a picture wider than the panel is cropped;
  libpng prints corrupt-data errors to stderr;
- quitting waits up to 2 s per stuck slow plugin, one after another; an abandoned thread
  may log during process teardown;
- `pingAllowed()` in the tests checks only the primary group.

## M5 — Polish and 1.0

- [ ] Window behaviour leftovers (sticky on all desktops; Wayland per ADR 0008) — the rest moved to M3
- [ ] Single instance, session restore
- [ ] Packaging: .desktop/metainfo validated, ebuild in `danrepo` overlay, release tarballs
- [ ] 1.0.0 release

## Next steps

M4 is done: plugin ABI v1.0 is frozen (ADR 0017), with cpufreq, ping and moon shipped
(disabled) in the AppImage. Next: plan M5 (polish and 1.0), and pick from the M4
follow-ups above and the minors below.

Left from the reviews (minor):
- M4 slice 2 reviews: STRING option values with commas are re-joined with ", " by QSettings
  (documented: lists cannot hold `,`); discovery is not cached (every Preferences opening
  dlopens the plugins again); the preferences page has no list editor (a line edit);
- M4 slice 1 reviews: descriptor ids are not checked for uniqueness; a metric id reused with
  another unit keeps the first unit; cpufreq does not fall back to `scaling_cur_freq` when
  `cpuinfo_avg_freq` opens but fails to read (arm64 idle domains) and ignores CPUs that come
  online later;
- slice 6: the WiFi panel reads wireless extensions (`/proc/net/wireless`), which Wi-Fi 7/MLO
  hardware no longer feeds ("--dBm", and a one-time kernel warning); a follow-up could ask
  nl80211 (`NL80211_CMD_GET_STATION` over raw generic netlink, no libnl) — needs an ADR;
- `state.ini` is written ~2 s after every start (the initial move/placement emits `moved()`);
  skip when the position did not change;
- only the saved top-left corner is checked against the screens (a window slightly past the
  edge loses its place; one barely inside a smaller screen is restored mostly off-screen);
- the Wayland guard compares `platformName() == "wayland"` (misses `wayland-egl`);
- a window hidden from the tray stays hidden if the tray goes away for good (restart works);
- Quit has no keyboard shortcut (Ctrl+Q);
- per-CPU user/system histories are registered even with `perCpu` off (~56 KiB): register
  them only when needed;
- a configured sensor that appears after startup keeps its chip-name label and never becomes
  the CPU-temperature chart; `[cpu] aggregate=false, perCpu=false` builds nothing silently;
- opening the right-click menu populates Qt's font database (~10 MiB private that stays);
- CTest's empty XDG directory is not created (works anyway).
- slice 5 review: unknown sections/keys or a syntax error in a theme.ini are silent; alpha
  in background colours is accepted although the window is opaque; single `A`/`a` and `yyyyy`
  are literals; theme names `.`/`..` are not rejected; `tst_session::applyThemeResizes` leaves
  `XDG_DATA_HOME` set if it fails; `theme.h` comment still points to ADR 0007; the Preferences
  clock preview does not warn when bitmap text cannot show non-Latin-1 names.
- slice 4 review: a large /proc/self/mounts (>16 KiB, containers) may truncate the
  Preferences' filesystem list; the order list shows Clock/Battery without option
  pages; no session-level test that Cancel leaves the file
  and panels untouched; after toggling decorations the window may shift by the frame size
  on some window managers.

Background from M2 (measure.sh runs, second-machine fixtures, perf-review follow-ups) is in
the git history and `docs/resource-budget.md`.
