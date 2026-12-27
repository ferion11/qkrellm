# Configuration

qkrellm reads one INI file at startup:

- `$XDG_CONFIG_HOME/qkrellm/qkrellm.conf` (usually `~/.config/qkrellm/qkrellm.conf`), or
- the file given with `--config <path>`.

There is nothing to set up: **without a file every option has its default**. The
**Preferences** window (right click on qkrellm, or the tray menu) edits everything below; OK
and Apply write the file and rebuild the panels at once, keeping the charts' history.
qkrellm writes the file only then. It refuses, with a message, to overwrite a file that has
a syntax error (your text would be lost) or that comes from a newer qkrellm. Problems never stop qkrellm: an unknown key is
ignored, an invalid value is replaced by its default and reported once on stderr
(`qkrellm: config: ...`). A syntax error that breaks the INI format (e.g. an unclosed
`[section`) makes qkrellm ignore the whole file, with a warning.

Design and later additions (preferences window, window options, themes): M3 design in
`docs/superpowers/specs/2026-11-30-m3-config-and-themes-design.md`; format decisions in
ADR 0007.

## Example

```ini
[General]
configVersion=2
order=host, cpu, clock, mem, net, sensors, battery, uptime

[swap]
enabled=false

[wifi]
enabled=false
```

## `[General]`

| Key | Default | Values |
|---|---|---|
| `configVersion` | `2` | Version of the file format (see below). Missing = 1. |
| `theme` | `dark` | `dark`, `light` or a user theme (`docs/themes.md`) |
| `font` | `bitmap` | `bitmap` (fixed 9 px atlases, light) or `system` (a system font: costs ~120 ms at start and ~10 MiB, ADR 0011) |
| `fontFamily` | *(application font)* | `font=system`: the family, e.g. `DejaVu Sans` |
| `fontSize` | `9` | `font=system`: pixel size, 6–32 |
| `dateFormat` | `MM-dd` | clock row label: `d dd ddd dddd M MM MMM MMMM yy yyyy`, `'text'` literal |
| `timeFormat` | `HH:mm` | clock row value: `H HH h hh m mm s ss AP ap`, `'text'` literal (`h`/`hh` are 12-hour only with `AP`/`ap`, as in Qt) |
| `singleInstance` | `true` | starting qkrellm again shows and raises the running window instead of opening another one on top of it; `false` allows several. One per user and display (ADR 0018) |
| `order` | `host, clock, cpu, load, mem, swap, disk, fs, net, wifi, sensors, battery, uptime` | Panel types from top to bottom, comma-separated. Types left out keep their default relative order after the listed ones; unknown or repeated names are reported and skipped. |

Day and month names (`ddd`, `MMM`, ...) come from the system language. The default bitmap
font covers Latin-1 only: names in other scripts (Cyrillic, Greek, CJK, ...) need
`font=system`, or they show as `?` in the panel (the Preferences preview uses a system font
and shows them correctly). Quote a format that contains a comma (`dateFormat="d, MMM"`).

## Panel types

One section per type, named by its key:

| Key | Panel |
|---|---|
| `host` | the machine's host name |
| `clock` | date and time |
| `cpu` | CPU usage chart |
| `load` | load average |
| `mem` | memory used, with chart |
| `swap` | swap used (only if swap is enabled) |
| `disk` | read + write throughput of all disks |
| `fs` | used space per mounted filesystem |
| `net` | throughput per network interface |
| `wifi` | WiFi signal (`wlan0 60%`, or in dBm), from `/proc/net/wireless` |
| `sensors` | temperatures and fans (hwmon) |
| `battery` | battery charge and time (only if there is a battery) |
| `uptime` | time since boot |

Every section accepts `enabled` (default `true`, `false` for `wifi`). Booleans are `true`,
`false`, `1` or `0` (any case). Section and key names are case-sensitive: write them
exactly as here (`perCpu`, `chartHeight`, ...); a misspelt key is ignored.

| Section | Key | Default | Meaning |
|---|---|---|---|
| `cpu` | `aggregate` | `true` | the all-CPU chart ("CPU") |
| | `perCpu` | `false` | one chart per logical CPU ("CPU0", "CPU1", ...); both `false` gives no CPU chart and a warning |
| `cpu`, `mem`, `swap`, `disk`, `net`, `sensors` | `chart` | `true` | draw the chart (for `sensors`: the CPU temperature chart) |
| | `chartHeight` | theme (36) | chart height in px, 4–200 |
| `mem`, `swap`, `fs` | `showTotal` | `true` | "7.1G / 62G" rather than "7.1G" (for `fs`: with `showBytes`); where that does not fit next to the label, "7.1G/62G", then "7.1G" |
| `fs` | `showBytes` | `false` | used space in bytes ("1.2G / 60G", like the memory row) rather than a percentage |
| `sensors` | `fanUnit` | `true` | "5300rpm" rather than "5300" |
| `wifi` | `percent` | `true` | the signal as a percentage ("48%") rather than in dBm ("-76dBm"): 2 × (dBm + 100), so -50 dBm or better is 100% and -100 dBm or worse 0% |
| `host`, `cpu`, `load`, `mem`, `swap`, `disk`, `uptime` | `label` | the host name, "CPU", "Mem", ... | the panel's name; for `cpu` the all-CPU chart |
| `sensors` | `show` | automatic | sensor ids to show, in order (below) |
| `net`, `wifi` | `interfaces` | automatic | interface names to show, in order |
| `fs` | `mounts` | automatic | mount points to show, in order (any filesystem, tmpfs too) |

Lists are comma-separated (`mounts=/tmp, /var/tmp/portage`); empty items are skipped and
repeats reported. Each item can carry its own label after `=`, replacing the default name:
`show=acpitz.thermal_zone0.temp1=zone0`, `mounts=/var/tmp/portage=portage`,
`interfaces=wlan0=wifi` (the first `=` separates name and label; no label = the default;
labels cannot contain commas, which separate the items).
`clock` and `battery` labels are dynamic and the per-CPU charts are always `CPU0`, `CPU1`...

An empty or absent list means the automatic choice:

- `sensors`: the CPU temperature (as a chart), the first temperature of every other chip,
  and every fan;
- `net`: every interface backed by a device (not `lo`, bridges, veth, tun...);
- `wifi`: one row named after the first interface listed in `/proc/net/wireless` at startup
  ("WiFi" if there was none); it follows that interface while it is listed, otherwise the
  first one that reports a level;
- `fs`: local disk filesystems (block devices; not squashfs, ISO 9660 or FUSE), each device
  once.

A configured device that does not exist shows "--": an interface that has not appeared since
qkrellm started (one that disappears later reads 0 until it is back), a sensor whose driver
is not loaded (reported once on stderr with the ids that are present, and looked for again
every 30 s), a mount point that is not mounted (never the usage of the filesystem
underneath). A WiFi row shows "--%" (or "--dBm") while its interface is not associated (or absent),
never the last level. `/proc/net/wireless` (wireless extensions) has limits: Wi-Fi 7/MLO
hardware (Intel BE200, MediaTek MT7925, ath12k...) always reads "--%" (the kernel no
longer reports it there and logs a one-time warning naming qkrellm), and so does a driver that
reports a relative level instead of dBm. nl80211 support is a possible follow-up. A type whose data does not exist on the machine (no battery, no swap) shows
nothing even if enabled.

### Sensor ids

`<chip>.<device>.<temp|fan><N>`, stable across boots (unlike `hwmonN` numbers), from
`/sys/class/hwmon/hwmon*/`: `name` is the chip, the `device` link's target the device (or
`hwmonN` when there is none), `temp<N>_input` / `fan<N>_input` the input. Examples:
`acpitz.thermal_zone0.temp1`, `coretemp.coretemp.0.temp2` (its `temp2_label` is "Core 0"),
`asus.asus-nb-wmi.fan1`. When several temperatures of one chip are shown, each row shows the
sensor's own label ("Core 0") instead of the chip name.

A complete example: `docs/examples/qkrellm-maintainer.conf`.

## `[Window]`

| Key | Default | Meaning |
|---|---|---|
| `decorations` | `true` | `false`: no title bar or border; move the window by dragging it with the left button |
| `skipTaskbar` | `false` | keep qkrellm out of the taskbar (`_NET_WM_STATE_SKIP_TASKBAR`) |
| `alwaysOnTop` | `false` | stay above other windows (`_NET_WM_STATE_ABOVE`) |
| `trayIcon` | `false` | an icon in the system tray: left click shows/hides the window, right click opens the menu. Outside the resource budget (ADR 0014) |

A right click on the window opens the same menu (Preferences, Quit), so qkrellm can be
closed without decorations or tray; Ctrl+Q on the window quits too. On X11, out-of-the-taskbar and on-top are asked of the
window manager the way GKrellM does (ADR 0015). Wayland has no such requests, so there (ADR
0019; a change made in a running window takes effect at the next start):

- with `alwaysOnTop=true`, `skipTaskbar=true` and `decorations=false`, a qkrellm built with
  `-DQKRELLM_WAYLAND=ON` is a panel of the compositor's top layer, if it supports
  wlr-layer-shell: above the windows (fullscreen ones excepted) and on every workspace. The
  compositor's window rules do not apply to it;
- otherwise, with either option on, qkrellm starts through XWayland;
- with `QT_QPA_PLATFORM=wayland` (no `xcb` in the list) and no layer shell, the two options do
  nothing: use the compositor's window rules.

The window position is not configuration: it is remembered in
`$XDG_STATE_HOME/qkrellm/state.ini` (default `~/.local/state/qkrellm/state.ini`), saved a
couple of seconds after the window moves and at exit. At start the window is moved fully
onto the screen it overlaps most; a position outside every current screen is ignored. Not for a normal native Wayland window,
which the compositor places.

## `[plugins]`

Plugins (`docs/plugin-api.md`) are off unless listed here; with none listed nothing is
searched or loaded.

```ini
[General]
order=host, clock, cpu, plugin.cpufreq, mem

[plugins]
enabled=cpufreq
```

| Key | Default | Meaning |
|---|---|---|
| `enabled` | *(empty)* | plugin names to load: the file name without `.so` (`[a-z0-9-]`) |

A plugin's rows go where `plugin.<name>` appears in `order` (after the panel listed before
it); an enabled plugin missing from `order` goes at the end. `plugin.<name>` entries of
plugins that are not enabled, invalid names and repeats are reported and skipped. Plugins
are looked for in `$QKRELLM_PLUGIN_PATH` (directories separated by `:`), then
`$XDG_DATA_HOME/qkrellm/plugins`, then `<prefix>/<libdir>/qkrellm/plugins` next to the
installed binary; a plugin that is missing or invalid is reported once and skipped.

In the Preferences window plugins appear in the panel list (checked = enabled, placed where
they are in the list) and each one has a page with its options.

### `[plugin.<name>]`

A plugin's options, e.g.

```ini
[plugin.cpufreq]
maximum=true
labels=p-cores=P, e-cores=E
chartHeight=12
```

Every plugin has these keys from qkrellm itself:

| Key | Default | Meaning |
|---|---|---|
| `interval` | the plugin's | seconds between updates, 1–3600 |
| `chart` | `true` | draw the charts of the rows that have one |
| `chartHeight` | theme (36) | chart height in px, 0–200 (0 = the theme's) |
| `labels` | the plugin's | `row=label` items replacing row labels (rows are named by the plugin, e.g. `p-cores`) |

The plugin's own options are listed in its documentation and on its preferences page; a bad
value falls back to the default with a warning (the preferences page shows that default and
leaves the written text alone unless you change the field). In list values, names and
labels cannot contain `,` or `=`. The section is kept when the plugin is
disabled or not installed, and keys the plugin does not know are kept too.

| Plugin | Key | Default | Meaning |
|---|---|---|---|
| `cpufreq` | `maximum` | `false` | the fastest core of each group instead of the average |
| `moon` | `southern` | `false` | the moon as seen from the southern hemisphere (mirrored: the waxing moon lit on the left) |
| `ping` | `hosts` | (none) | hosts to ping, names or addresses, each optionally `host=label` (at most 16); without hosts the plugin does not start |
| `ping` | `timeout` | `1000` | ms to wait for the replies of a round, 100–1500 (below the 2 s qkrellm waits for a round when it stops the plugin) |

`ping` sends one ICMP echo per host every 5 s (`interval`), all at once, on a thread of its
own; a host without a reply in time shows "--". It needs no privileges, but the system must
allow unprivileged ICMP for your group (`sysctl net.ipv4.ping_group_range`, the default on
most distributions; otherwise the rows show "--" and the log says how to allow it). Names
are resolved again every 10 minutes (a name that failed: after a minute). Changing the options restarts the plugin (Apply waits
at most 2 s for a round in progress); other changes in the preferences leave it running.

Apply keeps every plugin running, with its history, unless its own section or its enabled
state changed.

## Versions and migrations

- `configVersion` grows when the format changes. qkrellm converts older files when reading
  them (version 1 → 2: a saved `order` gets `host` at the top); the file itself is only rewritten when the user saves settings from the
  Preferences window.
- A file with a **newer** `configVersion` (written by a newer qkrellm) is read as far as it is
  understood and is **never overwritten**; a warning says so.

## Tests and benchmarks

CTest and `benchmarks/measure.sh` run qkrellm with an empty `XDG_CONFIG_HOME` and
`XDG_STATE_HOME`, so a developer's own configuration never changes their results, nor do they
move the developer's saved window position (on xcb this also leaves out the
user's Qt and fontconfig settings). `measure.sh --config FILE` measures a given file.
