# M3 — Configuration, preferences, window behaviour and themes (design)

- **Date:** 2026-11-30
- **Status:** Approved by the maintainer (2026-11-30)
- **Milestone:** M3 in `docs/roadmap.md` (absorbs the M5 window-behaviour item)

## 1. Intent

Today qkrellm decides everything itself: `src/app/main.cpp` builds a fixed list of panels
(clock, CPU, load, memory, swap, disk, filesystems, network, sensors, battery, uptime) from
whatever the machine has. The maintainer wants qkrellm to replace their tailored GKrellM
setup. M3 makes qkrellm configurable through a preferences window, while:

- **today's layout stays the default**: someone who never opens the preferences sees no
  change;
- **qkrellm stays light**: the cost of configuration (Qt's system fonts in the dialog) is paid
  only when the preferences window is opened, never on the default path.

### The maintainer's own setup (what M3 must be able to express)

On the development laptop (i7-12700H, 20 logical CPUs, X11):

| Panel | Configuration |
|---|---|
| CPU | one chart per logical CPU, all 20, no grouping, chart height 10 px |
| Temperatures | values only, no chart; only acpitz `thermal_zone0` and coretemp "Core 1" and "Core 9" |
| Fans | speed shown without the unit, so that e.g. "5300" fits |
| Disk | the one aggregate chart (as today), chart height 15 px |
| Network | one chart, only the interface in use (`wlan0`) |
| Memory | used RAM only: no total, no chart |
| WiFi | signal strength (new monitor) |
| Filesystems | only `/tmp` and `/var/tmp/portage` (both tmpfs) |
| Battery | percentage and charging/discharging, as today |
| Uptime | as today |

Window: no system decorations, not listed in the taskbar, always on top, with a tray icon
offering Preferences and Quit (the maintainer turns it on; off by default — section 6.5).

## 2. Goals

1. A configuration file with a version number and migrations (ADR 0007), read at startup.
2. A preferences window that edits it; **Apply** rebuilds the panels without restarting.
3. Per monitor type: enabled, position in the stack, chart on/off and chart height, and
   type-specific options (section 5).
4. Device selection: hwmon sensors, network interfaces, mount points (any filesystem,
   including tmpfs), WiFi interface.
5. Per-CPU charts (one per logical CPU), in addition to or instead of the aggregate chart.
6. Window options: no decorations (window moved by dragging it), not in the taskbar, always
   on top; position remembered.
7. A tray icon, off by default, with Preferences and Quit; the same menu on right-click over
   the window.
8. Themes: colours, sizes and font choice only — no images (section 8). One or two built-in
   themes; user themes from a directory.
9. Date and time format of the clock panel.
10. Font option: bitmap atlases (default, ADR 0011) or the system font
    (`SystemFontTextRenderer`, which already exists).
11. A WiFi signal monitor.

## 3. Non-goals

- Images in themes (PNG or SVG). SVG support is dropped (new ADR, section 8).
- Two panels of the same type with different options (e.g. two CPU sections). Possible later
  by migrating the file format (approach B below).
- Noticing devices that did not exist at startup and were not configured (a new USB NIC, a
  newly mounted disk). Configured-but-absent devices are handled (section 6.3).
- Per-disk charts (the maintainer uses the aggregate; can come later as a `disk` option).
- GKrellM theme or config compatibility (ADR 0009).
- Guaranteed stacking, taskbar and position behaviour on Wayland (ADR 0008): best effort
  only; X11 is the target.
- Plugin preference pages (M4; the page-per-type structure is chosen so plugins can add
  theirs).
- Sticky (all virtual desktops) — not requested; can be a later window option.

## 4. Anti-goals (failure even if it "works")

- The default path pays for configuration: Qt's font database populated, or private memory /
  startup moving, before the preferences window is opened. `tst_bitmaptext` keeps guarding
  this.
- Idle CPU over budget (2 ‰, ADR 0013) with the default configuration (which has no tray
  icon).
- A broken or hand-edited config file prevents startup or crashes: bad values fall back to
  defaults with a warning.
- An upgrade loses the user's settings (missing migration).
- A mount point that is not mounted silently reports the filesystem underneath it.

## 5. Approaches considered (chosen: A)

**A — one section per monitor type (GKrellM-like). Chosen by the maintainer.** Each type
appears once with its own options; the preferences window has a "General" page plus one
page per type. Covers the whole maintainer setup; maps onto M4 (a plugin brings its page).
Limit: no two panels of the same type with different options.

**B — free list of panel instances** (source + display options per entry; add, duplicate,
remove). Most flexible, but the dialog becomes a list editor with forms that change per
type and the file is harder to edit by hand. Nothing in the current needs requires it; A can
migrate to B later.

**C — selection only** (enable/disable and device choice; sizes and formats from the
theme). Simplest, but cannot express "temperatures without chart", "fan without unit" or
"RAM without total".

## 6. Design

### 6.1 Configuration file

`QSettings` INI at `$XDG_CONFIG_HOME/qkrellm/qkrellm.conf` (ADR 0007). Illustrative
schema — exact key names are the builder's, but every option below must exist:

```ini
[General]
configVersion=1
order=clock,cpu,load,mem,swap,disk,fs,net,wifi,sensors,battery,uptime
theme=dark                  ; built-in name or a user theme directory name
font=bitmap                 ; bitmap | system
dateFormat=MM-dd            ; clock panel (default reproduces today's "11-23 14:45")
timeFormat=HH:mm

[Window]
decorations=true
skipTaskbar=false
alwaysOnTop=false
trayIcon=false              ; off by default and outside the budget (6.5)
; the window position is runtime state, not configuration: $XDG_STATE_HOME/qkrellm/state.ini
; (slice 3), so qkrellm.conf is still only written by Apply

[cpu]
enabled=true
aggregate=true              ; the "CPU" chart (user + system)
perCpu=false                ; one chart per logical CPU
chart=true
chartHeight=36

[mem]
enabled=true
showTotal=true              ; "7.1G/62G" vs "7.1G"
chart=true
chartHeight=36

[sensors]
enabled=true
show=                       ; empty = today's defaultSelection(); else ids, in this order
chart=true                  ; CPU temperature as a chart (today) vs values only
fanUnit=true                ; "5300rpm" vs "5300"

[fs]
enabled=true
mounts=                     ; empty = today's automatic selection; else mount points

[net]
enabled=true
interfaces=                 ; empty = today's automatic selection
chart=true
chartHeight=36
```

- Types: `clock`, `cpu`, `load`, `mem`, `swap`, `disk`, `fs`, `net`, `wifi`, `sensors`,
  `battery`, `uptime`. Every type has `enabled`; chart-capable types (`cpu`, `mem`, `swap`,
  `disk`, `net`, `sensors`) have `chart` and `chartHeight` (theme default when absent).
- Device identifiers are stable across boots: hwmon sensors use the metric id suffix that
  already exists (`<chip>.<device or hwmonN>.<temp|fan><channel>`, e.g.
  `acpitz.thermal_zone0.temp1`); interfaces by name; mounts by mount point.
- **No file is written until the user applies something**: an absent file means "all
  defaults", so defaults can improve in later versions for users who never changed them.
- Unknown keys are ignored (and kept); invalid values fall back to the default with one
  `qWarning`. `configVersion` higher than supported: read what is understood, never write
  back without asking (avoid destroying a newer version's file).
- Migrations: a function per version step (`1 → 2`, …), unit-tested with INI fixtures.

### 6.2 Where things live

- **core** (QtCore only): the configuration model (plain structs with defaults), reading and
  writing through `QSettings`, validation and migrations. Unit-tested.
- **app**: a layout builder that turns (configuration + discovered devices) into monitors
  and panels — today's `main.cpp` panel code moves here, so Apply can call it again.
  Tray icon and window flags are wired here.
- **ui**: the preferences dialog, theme loading, `MainWindow` changes (drag to move,
  context menu, clearing panels).

### 6.3 Applying changes and absent devices

- **Apply/OK** writes the file and rebuilds: stop the sampler, destroy panels and monitors,
  build them again from the configuration, restart the sampler. The metric registry is kept
  (implemented in slice 4): rebuilt monitors get the same handles for the same ids, so the
  charts keep their history.
- A configured device that does not exist (interface down, mount not mounted, sensor
  missing) gets its panel with "--" and is read once it appears, without restart:
  - interface: retry opening its counters periodically (the sysfs path already reopens);
  - mount point: detect "not mounted" (e.g. `stat` device differs from its parent
    directory's, or a periodic look at `/proc/self/mounts`) — never show the parent
    filesystem's usage;
  - hwmon sensor: retry resolving the id periodically (hwmonN numbers change across boots).
  The retry period must keep idle CPU negligible (e.g. every 10–30 ticks).
- Automatic default selections stay as today, plus: read-only ISO 9660 mounts are no longer
  selected automatically (from the M2 live-USB fixture); explicitly configured mounts may be
  anything, tmpfs included.

### 6.4 Window behaviour

| Option | Mechanism (Qt only, no new module) | X11 | Wayland |
|---|---|---|---|
| No decorations | `Qt::FramelessWindowHint`; move by dragging with the left button via `QWindow::startSystemMove()` | yes | yes (compositor moves it) |
| Not in taskbar | `Qt::Tool` window type (sets the utility type, which taskbars skip); verify on the maintainer's WM | yes | no guarantee |
| Always on top | `Qt::WindowStaysOnTopHint` | yes | no guarantee |
| Remember position | save `pos()` to `state.ini` after a move and at exit, restore at start | yes | not possible |

Changing a flag at runtime needs the window re-shown; Apply does that. If `Qt::Tool` turns
out wrong on the maintainer's window manager (e.g. hidden when the app is inactive), the
fallback is setting `_NET_WM_STATE_SKIP_TASKBAR` through Qt's native interface — only if it
needs no new library; otherwise document the limitation.

### 6.5 Tray icon and menu

- `QSystemTrayIcon` (QtWidgets) with a menu: **Preferences…**, **Quit**. Left click shows or
  hides the main window (builder's call; mention in docs). Icon: the app icon
  (`packaging/io.github.ferion11.qkrellm.svg` → a pre-rendered PNG in resources, since SVG is
  not loaded).
- The same menu on right-click over the main window (needed when the tray is off and the
  window has no decorations).
- Closing the window quits, as today. With decorations off, Quit is in the menus.
- Qt talks to the panel over D-Bus (StatusNotifierItem) or XEmbed. libQt6DBus is already
  loaded indirectly through QtGui; the binary must still link only Core/Gui/Widgets
  (`budget.qt_modules`). Decided by the maintainer: the tray icon is **off by default** and
  **outside the resource budget** — the budget applies to the default configuration, which
  has no tray. Still measure idle CPU and private memory with it on and record them in
  `docs/resource-budget.md`, so users know what it costs.
- No tray available (no StatusNotifier host): `QSystemTrayIcon::isSystemTrayAvailable()`
  false → no icon, window menu still works.

### 6.6 Preferences window

- Created when opened, destroyed when closed. It uses Qt's normal widgets and system fonts:
  measured cost when opened ≈ 120 ms and ≈ 10 MiB private memory that likely stays after
  closing (ADR 0011) — accepted by the maintainer. The panels keep their own renderer.
- Pages: **General** (panel order with up/down, enable checkboxes, theme, font, date/time
  format, window options, tray) and one page per type with its options and device lists
  (discovered sensors with their current values, mounts including tmpfs, interfaces).
- Buttons: OK, Apply, Cancel. Opened from the tray menu and the window menu; a second
  request raises the open one.

### 6.7 Per-CPU charts

- `CpuMonitor` already registers `cpu<N>.busy` for every CPU. Per-CPU charts show the same
  two series as the aggregate (user + system), so the monitor gains per-CPU user/system
  metrics (builder's call if busy-only proves enough).
- Label "CPU0"… in the header; chart height from `cpu.chartHeight`.
- Budget: 20 charts of 10 px are drawn every tick. Decided by the maintainer: the
  maintainer's configuration does **not** have to fit 2 ‰ — measure and record it in
  `docs/resource-budget.md` as a heavy-configuration reference. The default configuration
  must stay ≤ 2 ‰.

### 6.8 WiFi signal monitor

- New pure parser for `/proc/net/wireless` (fixture from this laptop: `wlan0` quality 36,
  level −74 dBm), fuzzer, unit test, monitor sampled every tick (one small file).
- Shows the signal level, e.g. `wlan0 -74dBm` (builder's call: dBm vs quality %, keep it
  within 70 px). Interface: configured, else the first one listed. Not present → "--".
- Default: **disabled**, so the default layout stays as today.

### 6.9 Themes

- A theme is `theme.ini` only: the `Theme` struct's colours and sizes
  (`windowBackground`, `chartBackground`, `chartGrid`, `text`, `dimText`, `seriesPrimary`,
  `seriesSecondary`, `seriesMuted`, `panelWidth`, `chartHeight`, `panelPadding`). Missing
  keys take the built-in dark values.
- Built-in: `dark` (today's colours) and one light theme, compiled in as resources.
- User themes: `$XDG_DATA_HOME/qkrellm/themes/<name>/theme.ini`, listed in the dialog.
- New ADR: "Themes are colours and sizes; no images" — supersedes the SVG/image part of
  ADR 0007 (impact: no textured or bevelled skins; PNG images could be added later through
  QtGui without new dependencies if ever wanted).

### 6.10 Fonts and the clock

- `font=system` uses `SystemFontTextRenderer` with the default application font (size from
  the theme); the startup/memory cost is the user's choice and documented.
- Clock formats through `QLocale`/`QDateTime` patterns would allocate per tick; the builder
  must keep the clock panel allocation-free (e.g. pre-parse the pattern into fields and
  format with the existing `TextBuffer` helpers).

### 6.11 Editable labels (added 2026-11-30, maintainer's choice: approach A)

Long default names ("coretemp", "/var/tmp/portage") can be replaced by the user's own:

- Device lists take an optional label per item: `name=label`
  (`show=coretemp.coretemp.0.temp2=P-core, ...`, `mounts=/var/tmp/portage=portage`,
  `interfaces=wlan0=wifi`). The first `=` separates name and label; an empty label means the
  default.
- Single-panel types (`cpu` aggregate, `load`, `mem`, `swap`, `disk`, `uptime`) take
  `label=`.
- Default = today's label. Not labelled: `clock` and `battery` (their labels are dynamic) and
  the per-CPU charts (`CPU0`...).
- Rejected: a separate `[labels]` section (mount paths contain `/`, QSettings' group
  separator) and a `labels=` list parallel to the device list (reordering one list breaks
  the other).

## 7. Constraints

- Qt ≥ 6.5, modules Core/Gui/Widgets only (ADR 0002); `QSystemTrayIcon`, `QDialog` and
  `QSettings` are within them.
- Budget (ADR 0006/0013): default configuration ≤ 2 ‰ idle CPU, ≤ 16 MiB private, ≤ 150 ms
  startup; no allocation in sampling or `MainWindow::refresh` (allocation tests in
  `tst_sampling` / `tst_panels` extended to per-CPU, WiFi and config-built layouts).
- Config parsing in core and unit-testable (ADR 0007); outputs under `/tmp/qkrellm`.
- Docs to add: `docs/configuration.md` (file reference), `docs/themes.md`; ADRs as above.

## 8. Suggested order (each a branch reviewed by the maintainer)

1. Config model + file + migrations + layout builder (defaults reproduce today exactly);
   options editable in the file, applied at startup.
2. Per-CPU charts, sensor/interface/mount selection, value options (fan unit, mem total,
   chart on/off and height), absent devices, ISO 9660 default.
3. Window options + drag to move + window menu + tray icon (cost measured and recorded).
4. Preferences window with Apply.
5. Themes (`theme.ini`, built-ins, ADR) and font option; clock formats.
6. WiFi monitor.

## 9. Calls made during design (not asked of the maintainer)

- WiFi panel disabled by default (keeps today's default layout).
- Apply rebuilds everything; chart history is lost on Apply.
- No config file is written until the first Apply.
- Closing the window quits (as today); tray left click toggles the window.
- Read-only ISO 9660 mounts leave the automatic selection.
- A newer `configVersion` is read but never overwritten silently.

## 10. Left to the builder

Exact key names, dialog layout and wording, light theme colours, tray left-click behaviour,
WiFi display format, the retry periods for absent devices, and whether per-CPU charts need
the user/system split — each to be recorded where it is decided (ADR, docs or commit).
