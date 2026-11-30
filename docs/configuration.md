# Configuration

qkrellm reads one INI file at startup:

- `$XDG_CONFIG_HOME/qkrellm/qkrellm.conf` (usually `~/.config/qkrellm/qkrellm.conf`), or
- the file given with `--config <path>`.

There is nothing to set up: **without a file every option has its default**, and qkrellm
does not create the file on its own. Problems never stop qkrellm: an unknown key is
ignored, an invalid value is replaced by its default and reported once on stderr
(`qkrellm: config: ...`).

Design and later additions (preferences window, window options, themes): M3 design in
`docs/superpowers/specs/2026-11-30-m3-config-and-themes-design.md`; format decisions in
ADR 0007.

## Example

```ini
[General]
configVersion=1
order=cpu, clock, mem, net, sensors, battery, uptime

[swap]
enabled=false

[wifi]
enabled=false
```

## `[General]`

| Key | Default | Values |
|---|---|---|
| `configVersion` | `1` | Version of the file format (see below). Missing = 1. |
| `order` | `clock, cpu, load, mem, swap, disk, fs, net, wifi, sensors, battery, uptime` | Panel types from top to bottom, comma-separated. Types left out keep their default relative order after the listed ones; unknown or repeated names are reported and skipped. |

## Panel types

One section per type, named by its key:

| Key | Panel |
|---|---|
| `clock` | date and time |
| `cpu` | CPU usage chart |
| `load` | load average |
| `mem` | memory used, with chart |
| `swap` | swap used (only if swap is enabled) |
| `disk` | read + write throughput of all disks |
| `fs` | used space per mounted filesystem |
| `net` | throughput per network interface |
| `wifi` | WiFi signal (not implemented yet) |
| `sensors` | temperatures and fans (hwmon) |
| `battery` | battery charge and time (only if there is a battery) |
| `uptime` | time since boot |

Each section accepts:

| Key | Default | Values |
|---|---|---|
| `enabled` | `true` (`false` for `wifi`) | `true`, `false`, `1`, `0` (any case) |

A type whose data does not exist on the machine (no battery, no swap) shows nothing even if
enabled.

## Versions and migrations

- `configVersion` grows when the format changes. qkrellm converts older files when reading
  them; the file itself is only rewritten when the user saves settings (from the
  preferences window, in a later release).
- A file with a **newer** `configVersion` (written by a newer qkrellm) is read as far as it is
  understood and is **never overwritten**; a warning says so.

## Tests and benchmarks

CTest and `benchmarks/measure.sh` run qkrellm with an empty `XDG_CONFIG_HOME`, so a
developer's own configuration never changes their results.
