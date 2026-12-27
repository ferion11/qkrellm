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

Most M4 follow-ups were done before M5 (plan
`docs/superpowers/plans/2026-12-02-followups-before-m5.md`); the rest is under "Deferred"
below.

## M5 — Releases 0.9.x, then 1.0

Decided 2026-12-02 (design `docs/superpowers/specs/2026-12-02-v0.9.0-design.md`): instead of
one big M5, small releases v0.9.0 … v0.9.9, each refined from the maintainer's daily use and,
later, new users' requests, until 1.0.0 is planned. The only public artefact is the AppImage
(a tag `vX.Y.Z` publishes it through `.github/workflows/release.yml`; every push to `main`
refreshes the `qkrellm-git-g<commit>` continuous build). The maintainer writes the Gentoo
ebuild in the danrepo overlay; this repository keeps the live ebuild. A Wayland dependency
is allowed only as a build option (ADR 0019).

- [x] v0.9.0: About window, readable built-in themes, continuous AppImage named `git`,
      tag-triggered release AppImage, plugin USE flags in the live ebuild
- [x] v0.9.1: single instance (ADR 0018), WiFi signal as a percentage, "used / total" spaced
- [x] v0.9.2: the "already running" message reaches a redirected stderr on every Qt build
- [x] v0.9.3: "always on top" and "out of the taskbar" on Wayland (ADR 0019): XWayland, or a
      native layer-shell panel with `QKRELLM_WAYLAND`
- [ ] v0.9.x: refinements as they come up in daily use
- [ ] 1.0.0: planned when the 0.9.x series is satisfying (open items from the old M5 list:
      sticky window on all desktops on X11, session restore)

## Next steps

v0.9.3 is released by tagging `v0.9.3` on `main` once CI is green on that commit. Next: the
0.9.x refinements the maintainer reports from daily use.

Deferred (each with its reason; pick any when it matters):
- Wi-Fi 7/MLO: the WiFi panel reads wireless extensions (`/proc/net/wireless`), which this
  hardware no longer feeds ("--dBm", and a one-time kernel warning); asking nl80211
  (`NL80211_CMD_GET_STATION` over raw generic netlink, no libnl) needs an ADR and a slice
  of its own.
- Plugin ABI minors (1.1): mouse interaction with plugin rows; stopping a plugin stuck in
  `sample()` (today it is abandoned, and its thread may log during process teardown).
- Window (with the M5 window work): a window hidden from the tray stays hidden if the tray
  goes away for good (Qt has no signal for it; restarting works); after toggling decorations
  the window may shift by the frame size on some window managers.
- Opening the right-click menu populates Qt's font database (~10 MiB private that stays):
  inside Qt, needs a measurement-led change.
- Pictures: up to three copies are kept (staged, published, decoded; bounded by 256 px
  rows); one wider than the panel is cropped; libpng prints corrupt-data errors to stderr
  (Qt's own messages). A moon frame that exists but cannot be decoded leaves the row empty
  (the plugin cannot see the host's decode).
- Preferences: plugin discovery is not cached (it dlopens the plugins each time the dialog
  opens); no list editor (a line edit; STRING values cannot hold `,`, documented); the order
  list shows Clock/Battery without option pages; the clock preview does not warn when bitmap
  text cannot show non-Latin-1 names.
- cpufreq ignores CPUs that come online later; a configured sensor that appears after
  startup keeps its chip-name label and never becomes the CPU-temperature chart.
- Themes: alpha in background colours is accepted although the window is opaque; single
  `A`/`a` and `yyyyy` in clock formats are literals.
- Won't do: descriptor ids are not checked for uniqueness — the id is informational, a
  plugin's identity is its file name.

Background from M2 (measure.sh runs, second-machine fixtures, perf-review follow-ups) is in
the git history and `docs/resource-budget.md`.
