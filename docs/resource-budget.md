# Resource budget

qkrellm exists to be light. These numbers are requirements (ADR 0006), checked by
`benchmarks/measure.sh --check` and partly by CTest. Defaults live in
`benchmarks/budget.env`; changing one needs an ADR with measurements.

| Metric | Limit | How measured |
|---|---|---|
| Private memory at idle | ≤ 16 MiB | `Private_Dirty` in `/proc/<pid>/smaps_rollup` after 2 s settle |
| Idle CPU | ≤ 0.2 % (2 ‰) of one core, default monitors (ADR 0013) | `/proc/<pid>/schedstat` delta over the window (ns) |
| Startup | ≤ 150 ms | process start (`/proc/self/stat` starttime) → first paint, best of 5 |
| Linked Qt modules | Core, Gui, Widgets only | `readelf -d` (CTest `budget.qt_modules`) |
| Sampling and UI refresh | zero heap allocations in our code | malloc-interposing probe in `tst_sampling` and `tst_panels` (Qt's own paint allocations bounded), heaptrack spot checks |

RSS and PSS are logged for information; they are dominated by shared Qt/fontconfig pages.

## Running

```sh
cmake --preset release && cmake --build --preset release
benchmarks/measure.sh --check                 # offscreen; 3 runs x 10 s, median CPU checked
QT_QPA_PLATFORM=xcb benchmarks/measure.sh --runs 5 --seconds 60   # real X11 session
heaptrack -o /tmp/qkrellm/bench/heap /tmp/qkrellm/build/release/src/app/qkrellm
valgrind --tool=massif --massif-out-file=/tmp/qkrellm/bench/massif.out \
    /tmp/qkrellm/build/release/src/app/qkrellm --exit-after-first-paint
```

History: `/tmp/qkrellm/bench/results.tsv` (date, commit, startup, private, pss, rss, cpu).

## Baseline (M0, 2026-11-22, Qt 6.11.3, GCC 16, MinSizeRel+LTO, Gentoo x86_64)

| Platform | startup | private | PSS | RSS | CPU |
|---|---|---|---|---|---|
| offscreen | 129–132 ms | 11.5 MiB | 22.6 MiB | 53 MiB | 0 ‰ |
| xcb | 158–170 ms | 12.0 MiB | 23.7 MiB | 55 MiB | 0 ‰ |

## After bitmap text (M1, 2026-11-23, same machine and build type)

| Platform | startup | private | PSS | RSS | CPU |
|---|---|---|---|---|---|
| offscreen | 21 ms | 1.9 MiB | 11.3 MiB | 29 MiB | 0 ‰ |
| xcb | 44 ms | 2.5 MiB | 12.3 MiB | 31 MiB | 0 ‰ |

## End of M1 (2026-11-23): CPU panel, sampling at 1 Hz, release build, 30 s window

| Platform | startup | private | PSS | RSS | CPU |
|---|---|---|---|---|---|
| offscreen | 19 ms | 2.2 MiB | 11.4 MiB | 29 MiB | 0 ‰ |
| xcb | 39 ms | 2.7 MiB | 12.6 MiB | 32 MiB | 0 ‰ |

## M2 memory panel (2026-11-23): CPU + Mem panels (no swap on this machine), same setup

| Platform | startup | private | PSS | RSS | CPU |
|---|---|---|---|---|---|
| offscreen | 20 ms | 2.2 MiB | 11.4 MiB | 29 MiB | 0 ‰ |
| xcb | 43 ms | 2.7 MiB | 12.6 MiB | 32 MiB | 0 ‰ |
| xcb, + Swap panel | 36 ms | 2.7 MiB | 12.6 MiB | 32 MiB | 1 ‰ |
| xcb, 70 px, + 2 network panels | 35 ms | 2.7 MiB | 12.6 MiB | 32 MiB | 1 ‰ |
| xcb, + Disk panel | 42 ms | 2.7 MiB | 12.7 MiB | 32 MiB | 1 ‰ |
| xcb, + hwmon (Temp chart + 6 rows) | 47 ms | 2.7 MiB | 12.8 MiB | 32 MiB | 1 ‰ |

The CPU column above came from clock ticks rounded down (a "1 ‰" there means 1.0–1.9 ‰).
From here on CPU is measured exactly from `/proc/<pid>/schedstat` (ADR 0013):

| Setup (release, 60 s window) | startup | private | CPU |
|---|---|---|---|
| main before battery (precise re-measure) | 45 ms | 2.7 MiB | 1.56 ‰ (xcb) |
| + battery, /sys/block disks, hwmon tiers, header/chart repaint skipping, chart scrolling | 46 ms | 2.8 MiB | 1.0 ‰ (offscreen), 1.2–1.4 ‰ (xcb) |
| GKrellM 2 on the same machine, same method (for reference) | — | 6.2 MiB | 6.1 ‰ |

### End of M2 and errata to ADR 0013 (2026-11-23)

Old commits rebuilt and measured back to back (xcb, release, 60 s, schedstat, two rounds):

| Commit | CPU, round 1 / 2 |
|---|---|
| 26adef1 network | 1.01 / 1.25 ‰ |
| 1ba3ec2 + disk | 1.16 / 1.33 ‰ |
| 8c967a6 + hwmon | 1.41 / 2.10 ‰ |
| c61c233 + battery, filesystems and the ADR 0013 optimisations | 1.51 / 1.84 ‰ |
| + clock, load, uptime (end of M2) | 1.61 / 1.52 ‰ |

`measure.sh` at the end of M2: xcb 62 ms, 2.8 MiB, 1.69 ‰; offscreen 24 ms, 2.5 MiB, 1.16 ‰.

- Runs of the same binary differ by up to ~0.7 ‰: one 60 s run cannot resolve small changes,
  and a single check near 2 ‰ can fail by chance. Compare several interleaved runs.
- ADR 0013 says rounding hid "up to 1.9 ‰ since the network monitor". That was not measured:
  the network commit is 1.0–1.25 ‰; values near 2 ‰ first appear with hwmon.
- ADR 0013 says 6.3 MiB for GKrellM; 6324 kB is 6.2 MiB (one 60 s run, user's own config).
- ADR 0013 expects 0.6–0.8 ‰ of headroom; at the end of M2 it is about 0.3–0.5 ‰.
- The end-to-end effect of the repaint/scroll optimisations is within this noise: the
  per-read savings were measured in isolation, a total CPU gain was not demonstrated.
- The earlier "main before battery 1.56 ‰" row came from a stash build whose result was not
  checked; use the table above instead.

### Re-measured with `measure.sh --runs 5 --seconds 60` (2026-11-30, end of M2, 17bc3d9)

After a reboot, quiet machine (load ≈ 0.1):

| Platform | startup | private (max) | CPU median (min–max) |
|---|---|---|---|
| xcb | 45 ms | 2.8 MiB | 1.17 ‰ (1.09–1.27) |
| offscreen | 24 ms | 2.5 MiB | 0.96 ‰ (0.85–1.05) |

Same commit as the 1.52–1.69 ‰ of 2026-11-23: background load on the machine moves the
figure more than most code changes do. Compare only runs taken in the same session.

### After the M2 perf review fixes (2026-11-30, xcb, release, A/B alternated 3 × 2 runs × 40 s)

| Binary | CPU per round (median of 2) | all 6 runs, median |
|---|---|---|
| main (3e504a7) | 1.32 / 1.33 / 1.43 ‰ | 1.33 ‰ |
| hwmon fastest-of-3 + phases, battery deferred | 1.45 / 1.34 / 1.45 ‰ | 1.41 ‰ |

Within the noise, possibly +0.05–0.1 ‰: classifying on the fastest of three reads instead of
one keeps sensors near the 100 µs threshold (acpitz ~56 µs) at one read per tick, where one
slow first read used to put them on a 10 s period. That is the intended behaviour; the
threshold is what to tune if the cost matters. Startup 42 ms, private 2.8 MiB.

### Review follow-ups (2026-11-30)

- Chart scrolling A/B (xcb, release, 70 px panels, 12 × 40 s runs each, alternated):
  `QWidget::scroll` + new column 1.34 ‰ median, full chart repaint 1.345 ‰; with scrolling
  Qt allocated 181 times per tick in `tst_panels` (xcb) against 97, and private memory was
  ~10 KiB higher. Scrolling was removed.
- Qt allocations per tick in `tst_panels`' 4-panel window after the follow-ups: refresh 12,
  paint ~70 (offscreen and xcb); our code: 0.
- Network counters, thread CPU per read at 1 Hz (eth0 + wlan0 shown, 3 interfaces):
  /proc/net/dev 60 µs; four `statistics/{rx,tx}_bytes` files 71–73 µs (each file queries
  the driver). Hence sysfs only when the host has > 2 × as many interfaces as shown.
- The extra EOF pread on sysfs attributes was ~0.5 µs per file; removed anyway.

### M3 slice 2: configurable panels (2026-11-30, xcb, release, 5 × 40 s)

| Configuration | startup | private (max) | CPU median (min–max) |
|---|---|---|---|
| default (`budget: OK`) | 47 ms | 2.9 MiB | 1.34 ‰ (1.22–1.39) |
| maintainer's (`docs/examples/qkrellm-maintainer.conf`: 20 per-CPU charts of 10 px, 5 sensor rows, no load/swap) — reference only | 39 ms | 3.0 MiB | 1.44 ‰ (1.27–1.52) |

Private memory of the default grew ~56 KiB since slice 1: per-CPU user/system histories (40
metrics × 256 samples) are registered even when `perCpu` is off.

### M3 slice 3: window options and tray icon (2026-11-30, Fluxbox/Xorg, release, xcb)

- Default configuration, A/B against `main` (3 rounds × 2 runs × 40 s): 1.21 ‰ vs 1.205 ‰;
  private +~50 KiB (application icon and menu created at startup).
- `trayIcon=true` (XEmbed tray), outside the budget (ADR 0014): startup 99–103 ms vs 52–56 ms,
  private +~70 KiB, CPU within the session's noise (table in ADR 0014).

### M3 slice 4: preferences (2026-12-01, release, Xvfb)

Private memory: 3.0 MiB at idle → 12.8 MiB once the right-click menu is opened (the menu,
like the Preferences window, uses Qt's widgets and system fonts: the font database is
populated, ADR 0011) → 12.9 MiB with the Preferences window open; it stays after closing.
Accepted by the maintainer (spec 6.6); the default path (startup, idle without opening a
menu) is unchanged.

### M3 slice 5: themes, font, clock formats (2026-12-01, release, xcb)

- Default configuration, A/B against `main` (3 rounds × 2 runs × 40 s, busier machine than in
  the morning): 1.71 ‰ vs 1.62 ‰ median; private +~35 KiB (day/month names, theme).
  `measure.sh --check` (5 × 40 s): 45 ms, 3.0 MiB, 1.77 ‰ — OK.
- `theme=light`: 51 ms, 3.0 MiB, 1.69 ‰ (same as the default).
- `font=system` (the user's choice, ADR 0011): 189 ms startup, 12.0 MiB private, 2.15 ‰ —
  Qt's font database and `drawText` instead of the atlases.

### M3 slice 6: WiFi panel (2026-12-01, release, offscreen)

- Default configuration (`wifi` off), A/B against `main` (3 rounds × 2 runs × 40 s): 1.43 ‰
  vs 1.50 ‰ (round 3: 1.40 vs 1.40), private +~16 KiB (code) — within noise.
  `measure.sh --check` (5 × 40 s): 23 ms, 2.7 MiB, 1.49 ‰ — OK.
- `[wifi] enabled=true` (the user's choice, off by default): 1.71–1.91 ‰, about +0.3 ‰
  over the default — one /proc/net/wireless read (24 µs hot, which asks the driver for
  station info) and one header repaint per tick.
- Maintainer's configuration, now with WiFi: 22 ms, 2.8 MiB, 1.61 ‰ (reference only).
- These runs used the offscreen platform (no DISPLAY in the session), so absolute numbers
  are lower than the xcb ones above; the A/B comparison is what counts.

### M4 slice 1: plugin core and cpufreq (2026-12-01, release, offscreen)

- Default configuration (no plugin enabled: nothing searched or loaded), A/B against `main`
  (3 rounds × 2 runs × 40 s): 1.37 ‰ vs 1.40 ‰ median — noise; private +~14 KiB (the
  plugin host code). `measure.sh --check` (5 × 40 s): 24 ms, 2.7 MiB, 1.10 ‰ — OK.
- `cpufreq` enabled after `cpu` (the user's choice): same rounds 1.37–1.79 ‰, about
  +0.25 ‰ and +~70 KiB private (the library, two rows with charts); alone later 23 ms,
  2.7 MiB, 1.06 ‰. Reading 20 CPUs' `cpuinfo_avg_freq` costs ~230 µs per round at 1 Hz
  (`scaling_cur_freq` ~210 µs, measured from Python including its overhead): the average
  file is kept for its meaning (average over the interval, not an instant).

### M4 slice 2: plugin options and Preferences (2026-12-01, release, offscreen)

- Default configuration, A/B against `main` (3 rounds × 2 runs × 40 s): 1.16 ‰ vs 1.23 ‰
  mean (rounds 1.02/1.14, 1.21/1.17, 1.26/1.38) — within this machine's noise: nothing new
  runs per tick and nothing is looked up without plugins (discovery only when Preferences
  opens); private +~35 KiB (code). `measure.sh --check` (5 × 40 s): 25 ms, 2.7 MiB,
  1.34 ‰ — OK.

### M4 slice 3: slow plugins, instances across Apply, ping (2026-12-01, release, offscreen)

- Default configuration, A/B against `main` (3 rounds × 2 runs × 40 s): 0.98 ‰ vs 1.09 ‰
  mean (rounds 0.94/1.25, 1.01/0.94, 1.00/1.07) — noise: no thread exists without a slow
  plugin; private +~24 KiB (code). `measure.sh --check` (5 × 40 s): 26 ms, 2.7 MiB,
  0.95 ‰ — OK.
- `ping` enabled (`hosts=127.0.0.1`, every 5 s, 3 × 40 s): 1.02 ‰, private +~70 KiB
  (the plugin, its idle thread and the resolver): one wake-up of its thread per round, the
  window's tick unchanged.

### M4 slice 4: pictures, text rows, moon (2026-12-01, release, offscreen)

- Default configuration, A/B against `main` (3 rounds × 2 runs × 40 s): 0.96 ‰ vs 1.01 ‰
  mean (rounds 0.93/1.04, 1.07/0.97, 0.89/1.04) — noise; private +~16 KiB (code).
  `measure.sh --check` (5 × 40 s): 25 ms, 2.7 MiB, 1.00 ‰ — OK.
- `moon` enabled (3 × 40 s): 0.95 ‰, private +~210 KiB: the decoded 96 px frame kept for
  rescaling, its 48 px pixmap and the PNG bytes. One round per hour, a picture only when
  the frame changes (about once a day); text rows and `set_text` allocate nothing.

### M4 slice 5: ABI v1.0 freeze, plugins in the AppImage (2026-12-02, release, offscreen)

- Default configuration, A/B against `main` (3 rounds × 2 runs × 40 s): 0.99 ‰ vs 1.06 ‰
  mean (rounds 0.97/0.95, 1.09/1.07, 0.92/1.18) — noise; the baseline was a plain
  MinSizeRel build (its private memory, 2856 KiB, is not comparable). `measure.sh --check`
  (5 × 40 s): 23 ms, 2.7 MiB, 0.97 ‰ — OK.
- All three bundled plugins enabled (`cpufreq`, `ping` on 127.0.0.1, `moon`; 3 × 40 s):
  1.31 ‰, private 3.1 MiB (+~320 KiB), startup 26 ms. Enabling plugins is the user's
  choice and outside the 2 ‰ requirement (spec §6.7), but even all three stay within it.

### Follow-ups before M5 (2026-12-02, release, offscreen)

- Default configuration, A/B against `main` (same preset, 3 rounds × 2 runs × 40 s):
  private 2746–2748 KiB vs 2808–2812 KiB (−62 KiB: no per-CPU histories while `perCpu`
  is off, the default); CPU 1.30 ‰ vs 1.32 ‰ mean — noise. `measure.sh --check`
  (5 × 40 s): 22 ms, 2.7 MiB, 1.32 ‰ — OK.
- All three bundled plugins (as in slice 5): 1.24 ‰, private 3.0 MiB, startup 28 ms.

### v0.9.0 (2026-12-02, release, offscreen)

- Default configuration, A/B against `main` (3 rounds × 2 runs × 40 s): private 2752–2756 KiB
  vs 2748 KiB (+4–8 KiB: the About menu action; the dialog is built only when opened);
  startup 23–24 ms vs 24–25 ms; CPU 1.21–1.25 ‰ vs 1.19–1.37 ‰ — noise.
  `measure.sh --check` (3 × 10 s): 2.7 MiB, 1.42–1.56 ‰ — OK.

### v0.9.1 (2026-12-25, release, offscreen)

- Default configuration, A/B against v0.9.0 rebuilt on the same day (2 runs × 10 s each):
  private 3276–3280 KiB vs 3260–3264 KiB (+16 KiB: the instance lock and its socket notifier);
  startup 24–26 ms vs 23–25 ms; CPU 1.16–1.57 ‰ vs 1.17–1.31 ‰ — noise. `measure.sh --check`
  (3 × 10 s): 1.33 ‰ — OK. Both builds use ~500 KiB more than on 2026-12-02: the system
  changed, not qkrellm.

### v0.9.3 (2026-12-27, release, offscreen)

- Default configuration, A/B against v0.9.2 rebuilt on the same day (2 runs × 10 s each):
  private 3280 KiB vs 3284 KiB; startup 27 ms vs 23 ms; CPU 1.05–1.16 ‰ vs 1.35–1.39 ‰ — noise.
- Built with `QKRELLM_WAYLAND=ON`: private 3504–3516 KiB (+230 KiB: LayerShellQt and
  QtWaylandClient are loaded, whatever the platform); startup 27 ms; CPU 1.23–1.37 ‰.

Cold per-read costs at 1 Hz (thread CPU time): /proc/stat 137 µs, /proc/diskstats 100 µs vs
/sys/block/<disk>/stat 10–16 µs, /proc/net/dev 34 µs, /proc/meminfo 28 µs, coretemp 57 µs,
battery uevent 357 µs (first read each second refreshes ACPI; any attribute costs that),
AC adapter 93 µs. Hot-loop measurements are 3–5× lower and misleading for a 1 Hz app.

hwmon read costs on the reference laptop (per read): coretemp ~5 µs CPU; acpitz ~55 µs;
iwlwifi ~17 µs CPU / 150 µs wall; Asus WMI fans ~0.6 ms CPU; NVMe 3–15 ms wall
(~0.1 ms CPU). Reading everything every second measured 4 ‰ CPU, hence the slow-sensor
period in `HwmonMonitor`.

M0 findings (before bitmap text):
- ~41 MiB of RSS is file-backed and shared: libQt6Gui/Widgets/Core (~17 MiB),
  two fontconfig caches (~8 MiB), locale archive (~2 MiB), libstdc++.

## Text rendering investigation (M1, 2026-11-23)

Machine: 6 240 installed fonts. Details and decision: ADR 0011.

| Scenario (one 11 px string) | first text ready | private memory |
|---|---|---|
| no text | — (first paint ≈ 20 ms) | 1.7 MiB |
| Qt + system fonts | 117 ms offscreen / 130 ms xcb | 11.5 MiB |
| Qt + minimal fontconfig (DejaVu only) | 17 ms | 2.6 MiB |
| bitmap glyph strip (`drawPixmap`) | 3 ms | 1.95 MiB |

- The M0 "~9.8 MiB heap" and "~120 ms first drawText" are the same cause: Qt populating its
  font database from fontconfig (≈ 87 ms) + font matching (≈ 28 ms). heaptrack: 5.6 of
  7.06 MiB peak heap allocated inside libfontconfig, one allocation per installed font.
- Rasterising text is ≈ 0.3 ms; syscalls ≈ 14 ms in total — the cost is CPU.
- Cost scales with the user's installed fonts, so it cannot be budgeted unless panels avoid
  system fonts → bitmap atlases by default (ADR 0011).
- Implemented in M1: see "After bitmap text" above.

Reproduce with the standalone experiment in `benchmarks/text-cost/` (usage in its
`main.cpp`; modes `notext`, `system`, `appfont`, `gen`, `bitmap`), and profile the app with
`heaptrack -o /tmp/qkrellm/bench/heap <binary> --exit-after-first-paint`.
