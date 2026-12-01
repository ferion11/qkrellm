# M4 — Plugin ABI v1 — Design

Status: approved approach A and licence option B; document for the maintainer's approval
(2026-12-01).
Builds on ADR 0004 (stable C ABI, plugins never link Qt, the host draws) and
`docs/plugin-api.md` (v0 draft and its "to design in M4" list).

## 1. Intent

qkrellm stays small: the core covers the common monitors, and anything more specialised
comes as a plugin that a machine installs and enables only if it needs it. The maintainer's
reasons: specialised hardware (dynamic CPU frequency, GPUs, Raspberry Pi), quick network
diagnostics (ping), small utilities in the same bar (moon phase, periodic images), and
modularity — **a plugin that is not enabled must cost nothing**.

M4 designs the plugin ABI, implements the host side, ships three real plugins that use
every part of it, and then **freezes ABI v1**: from then on the ABI only grows compatibly
(append-only, minor versions).

## 2. Goals

1. ABI v1 (C11, no Qt): a plugin declares rows (label, value format, optional chart, or
   an image), the host asks it for values at a declared period, and draws everything with
   the same panels, charts, fonts and themes as the built-in monitors.
2. Slow plugins (network, external libraries) never block the window: the host runs their
   sampling on a thread of their own.
3. Per-plugin options declared by the plugin, stored by the host in `qkrellm.conf`, edited
   on a generated Preferences page; Apply recreates the plugin.
4. Images: a plugin can show a picture (PNG or raw pixels) in a row.
5. Three plugins, written in C against the public headers only, shipped with qkrellm:
   - **cpufreq** — dynamic CPU frequency, split into P-cores and E-cores on hybrid CPUs;
   - **ping** — round-trip time to configurable hosts;
   - **moon** — the moon phase as an image.
6. Freeze v1: layout asserts, docs complete (`docs/plugin-api.md`), new ADR, licence of the
   public headers decided.

## 3. Non-goals

- E-mail checking (dropped by the maintainer: Gmail in the browser; IMAP would bring TLS
  and password storage).
- Mouse interaction with plugin rows (clicks, scroll, drag) — none of the three plugins
  needs it; it can come as a v1 minor version (new optional callback at the end of the
  descriptor).
- Plugins in separate processes (crash isolation): each process would cost a few MiB,
  against the project's reason to exist. Plugins are in-process `.so` files (ADR 0004).
- Plugins drawing with their own code, or linking Qt.
- A plugin store, downloads or signature checks; plugins are files the user installs.
- GKrellM plugin compatibility (ADR 0009).

## 4. Anti-goals (failure even if it works)

- Any cost with no plugin enabled: no directory scan, no `dlopen`, no thread at startup;
  the default budget (≤ 2 ‰, ≤ 16 MiB, ≤ 150 ms) and the default window unchanged.
- A plugin that can freeze the window (a hanging `getaddrinfo`, a lost ping).
- A plugin API that only works from C++ or needs Qt headers.
- An ABI frozen with parts no real plugin has exercised.

## 5. Approaches considered

| | How a plugin delivers data | Trade-off |
|---|---|---|
| **A (chosen)** | Plugin declares rows at creation; the host calls `sample()` at the plugin's period (on the plugin's own thread if it is slow) and the plugin answers with `host->push(row, value)` / `set_text` / `set_image`. | Same model as the built-in monitors (one timer, period ticks, zero allocation per tick); a few more host functions to freeze. |
| B | Plugin runs its own threads and pushes values at any time from any thread. | Freer for the plugin, but every slow plugin re-implements threading; the host needs thread-safe queues at all times; "is the plugin alive?" is unclear; easier to crash the host. |
| C | Plugin returns formatted text lines. | Smallest ABI, but no real charts/units/theme formats, text parsing and allocation every tick, no images. |

Out-of-process plugins were rejected separately (section 3).
The maintainer picked **A**.

## 6. Design

### 6.1 Files, discovery, enabling

- A plugin is `<name>.so` (`name`: `[a-z0-9-]+`, e.g. `cpufreq`), exporting only
  `qk_plugin_entry` (as in v0). The **name** (file basename) is how the configuration
  refers to it; the descriptor's reverse-DNS `id` is for logs and uniqueness.
- Search path, first match wins: `$QKRELLM_PLUGIN_PATH` (colon-separated; tests and
  development), `$XDG_DATA_HOME/qkrellm/plugins`, `<prefix>/lib/qkrellm/plugins` (relative
  to the executable, so it also works inside the AppImage).
- `qkrellm.conf`:
  ```ini
  [General]
  order=host, clock, cpu, plugin.cpufreq, ..., plugin.ping, plugin.moon, uptime

  [plugins]
  enabled=cpufreq, ping, moon      ; default: empty (no plugin loaded at all)

  [plugin.ping]
  hosts=1.1.1.1, 192.168.0.1=router   ; name=label, as in device lists
  interval=5
  ```
  Plugin lists use the same `name=label` items as the built-in device lists (the first
  `=` separates them; one shared parser).
  `plugin.<name>` entries can appear in `order`; an enabled plugin missing from `order`
  goes at the end. `configVersion` stays 2: the keys are additive, and an older qkrellm
  only warns about the unknown order entries.
- Startup: only the enabled plugins are looked up (stat of `<dir>/<name>.so`, no directory
  listing) and `dlopen`ed (`RTLD_NOW | RTLD_LOCAL`). A missing or rejected plugin → one
  warning, its rows are not shown, startup continues.
- The Preferences window lists every plugin found on the search path (directory listing
  and `dlopen` + `dlclose` of each to read its descriptor — only when the dialog opens).

### 6.2 ABI v1 (sketch; final layout is the builder's within these rules)

`QK_ABI_VERSION_MAJOR 1`, `MINOR 0`. All rules of `include/qkrellm/AGENTS.md` apply
(fixed-width fields, `struct_size` first, append-only, no enums/bool/size_t in structs).

Plugin descriptor (static in the plugin), v0 fields plus:
- `description` (UTF-8, one line, for Preferences);
- `period_ms` — wanted sampling period (the host rounds to whole ticks, minimum one tick;
  an option may override it, see 6.4);
- `flags` — `QK_PLUGIN_SLOW`: `sample()` may block; the host calls it on the plugin's own
  thread;
- `options`, `option_count` — the option schema (6.4);
- `create(host, config, &instance)` — gets the option values; declares its rows here;
- `sample(instance)` → `qk_status`;
- `destroy(instance)`.

Host API (owned by the host, valid until `destroy`), v0 fields plus:
- `add_row(ctx, const qk_row_desc*)` → row id, or an error. Only during `create`.
  `qk_row_desc`: `label` (UTF-8), `format` (`QK_FORMAT_NUMBER`, `PERCENT`, `CELSIUS`, `RPM`,
  `BYTES`, `BYTES_PER_SECOND`, `HERTZ` → "800MHz"/"3.2GHz", `MILLISECONDS` → "12ms",
  `DBM`, `TEXT`, `IMAGE`), `chart` (0/1), `chart_max` (0 = auto scale), `image_width`,
  `image_height` (logical px, `IMAGE` rows only).
- `push(ctx, row, double value)` — NaN = no value ("--"); feeds the header and the chart.
- `set_text(ctx, row, const char* utf8)` — dynamic value text for `TEXT` rows (or the label
  of any row); copied into the row's fixed buffer, truncated (31 UTF-16 units).
- `set_image_png(ctx, row, const void* data, uint32 size)` and
  `set_image_rgba(ctx, row, uint32 width, uint32 height, uint32 stride, const void* pixels)`
  — copied; decoded/scaled by the host (QtGui, already linked) to the row's size and the
  window's device pixel ratio. Images change rarely, so these may allocate on the host side.
- `plugin_dir(ctx)` — the directory the `.so` was loaded from (for data files such as PNGs).
- `log(ctx, level, message)` — as in v0.

Threading contract:
- `create`, `destroy` and `add_row`: the main thread.
- `sample` and the `push`/`set_*` calls it makes: the main thread for normal plugins; the
  plugin's own thread for `QK_PLUGIN_SLOW` ones. The host never calls one instance
  concurrently with itself.
- A slow plugin's values go to a per-plugin staging area (mutex, preallocated) and are
  published to the metric registry on the main thread at the next tick; its panels repaint
  then. If its previous `sample()` has not returned when the next is due, that one is
  skipped (no queue). A `sample()` running longer than 30 s → one warning (it cannot be
  killed).
- The window never waits on a plugin:
  - plugin instances live outside the layout rebuild: Apply destroys and recreates a
    plugin only when its own options or its enabled state changed (a theme or panel
    change keeps it running, with its history);
  - destroying a slow plugin (Apply, quit) waits at most 2 s for a running `sample()`;
    after that its thread is detached, the instance and the library are leaked (no
    `destroy`, no `dlclose`) and one warning is logged.
- `sample()` returning `QK_ERROR`: its rows get NaN for that round; 10 errors in a row →
  one warning (the plugin keeps being sampled, so it recovers when its source comes back).

Zero allocation: a normal plugin's `sample()` → `push` path does not allocate on the host
side (allocation tests as for the built-in monitors). Text and images are copied into
storage sized at `add_row`; only image *changes* may allocate.

### 6.3 Host side (`src/pluginhost/`, QtCore + QtGui for images)

- `PluginLibrary` — `dlopen`, entry lookup, version and descriptor validation
  (`abi_major == 1`, `struct_size` sane, required pointers non-null, strings present).
- `PluginInstance` — a `core::Monitor` (period in ticks): owns the instance, its rows
  (each row = metrics in the `MetricRegistry` + fixed text buffer + image), and for slow
  plugins a `std::thread` + staging buffer.
- The layout builder gets a `plugin.<name>` kind: rows become `ui::PanelSpec`s (header
  with the row's format, optional chart). `IMAGE` rows become a new small panel type
  that draws a cached `QPixmap` centred (no scaling per paint).
- `qk_status` and logs are prefixed with the plugin name; every call into the plugin is
  guarded by a `noexcept` boundary on the host side.
- A crash inside a plugin (SIGSEGV) crashes qkrellm: in-process is a decision (section 3),
  documented in `docs/plugin-api.md`.

### 6.4 Plugin options

- `qk_option`: `key`, `label`, `type` (`QK_OPTION_BOOL`, `INT` with min/max, `STRING`,
  `STRING_LIST` — items may carry `name=label` like device lists), `default` (as text).
- The host reads `[plugin.<name>]`, validates against the schema (bad value → default +
  one warning, like the rest of the configuration), and passes a `qk_config` view to
  `create`: `get_bool/get_int/get_string(key)`, `list_count/list_item(key, i)` (strings
  owned by the host, valid during `create`).
- Reserved keys every plugin gets from the host without declaring them: `interval`
  (seconds, overrides `period_ms`), `chart` and `chartHeight` (like built-in sections).
- Preferences: a "Plugins" page (found plugins, enable checkbox, description) and one page
  per enabled plugin generated from its schema (check box, spin box, line edit, editable
  list). Apply = rebuild (the same path as today); a plugin is destroyed and recreated with
  its new options, its chart history kept when its row ids and metrics are unchanged.

### 6.5 The three plugins (C11, `plugins/<name>/`, public headers only)

**cpufreq**
- Hybrid detection: `/sys/devices/cpu_core/cpus` and `/sys/devices/cpu_atom/cpus` (here
  0–11 and 12–19). Rows "P-cores" and "E-cores", `HERTZ`, with chart; non-hybrid: one row
  "CPU". Labels editable (option).
- Value per group: average of the cores' current frequency (BOOL option `maximum`: the
  fastest core instead — changed from `show=average|max` in slice 2: a check box in the
  generated preferences page; another mode would be another option).
  Source: `cpuinfo_avg_freq` when present (kernel ≥ 6.13, average over the last
  interval), else `scaling_cur_freq`; files opened once, `pread` (builder measures both
  and records the cost: on intel_pstate each read samples APERF/MPERF on that CPU).
- Normal (not slow), default period 1 s.

**ping**
- Option `hosts` (list, `name=label`), `interval` default 5 s, `timeout` default 1000 ms.
- Unprivileged ICMP echo: `socket(AF_INET/AF_INET6, SOCK_DGRAM, IPPROTO_ICMP/ICMPV6)`
  (allowed by `net.ipv4.ping_group_range`, here `0 2147483647`). If it is not allowed:
  rows show "--" and one log line explains the sysctl. No setuid, no spawning `ping`.
- `QK_PLUGIN_SLOW`: name resolution and the wait happen on its thread; all hosts pinged
  in parallel per round (one socket, `poll` with the timeout). `getaddrinfo` cannot be
  timed out, so names are resolved once and then every 10 minutes (and after a failure),
  not every round; a hanging resolver only delays ping's own rows (section 6.2).
- One row per host, `MILLISECONDS`, optional chart; "--" on timeout/unreachable.

**moon**
- Phase computed locally from the date (no network): illuminated fraction and
  waxing/waning; refreshed every hour.
- An `IMAGE` row with the phase picture plus a row like "Moon 64%".
- Pictures: a set of PNG frames (e.g. 32 phases, 1× and 2×) **made for this project**
  (generated by a script in `tools/` and committed, or generated at build time —
  builder's call), installed next to the plugin and read with `plugin_dir`. Nothing
  copied from other programs (licensing).

### 6.6 Delivery slices (each: plan → build → review → merge)

Until slice 5 the ABI stays **v0** (`QK_ABI_VERSION_MAJOR 0`, MINOR bumped per slice,
breaking changes allowed and noted in the CHANGELOG; plugins documented as unstable in any
release made meanwhile). Slice 5 sets 1.0 and freezes it.

1. ABI core + host loader + rows/formats + `[plugins]`/`order` + **cpufreq**; example
   plugin and ABI tests updated.
2. Options + Preferences (plugin list, generated pages) + Apply.
3. Slow plugins (threads, staging) + **ping**.
4. Images + **moon** (and its PNG frames).
5. Freeze: `docs/plugin-api.md` complete, new ADR "Plugin ABI v1" (supersedes the v0
   status of ADR 0004), the plugin exception (section 7), `abi-guardian` + `perf-reviewer` passes,
   AppImage ships the plugins (disabled), budget recorded with all three enabled.

### 6.7 Budget

- Default (no plugin enabled): unchanged — measured A/B against `main` in every slice.
- Each plugin's cost is measured and recorded in `docs/resource-budget.md` (like `font=system`
  and `wifi`); enabling plugins is the user's choice and outside the 2 ‰ requirement.

## 7. Licence (decided by the maintainer)

The core and the three plugins stay GPL-3.0-or-later. `plugin.h` and `plugin.hpp` stay
GPL-3.0-or-later **with an additional permission under GPL-3.0 section 7**: a plugin that
interacts with qkrellm only through these headers (the `qk_plugin_entry` symbol and the
structures and functions they declare) may be distributed under any licence; the
permission does not extend to modified versions of qkrellm itself. Text in a `LICENSE`
exception file (e.g. `LICENSES/qkrellm-plugin-exception.txt`), referenced from both headers'
SPDX lines (`GPL-3.0-or-later WITH LicenseRef-qkrellm-plugin-exception`) and from
`docs/plugin-api.md`; recorded in the slice 5 ADR. Wording is the builder's, modelled on
existing GPL plugin/linking exceptions, and flagged to the maintainer as not legal advice.

## 8. Left to the builder

Exact struct layouts and names within the rules above; staging buffer details; the image
panel's look (centred, theme background); PNG frame count and generation; how Preferences
lays out generated pages; test fixtures for cpufreq (sysfs tree) and a fake ICMP path for
ping tests (e.g. an injectable socket function or a loopback test only).
