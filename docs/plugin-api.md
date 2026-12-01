# Plugin API

> **Status: v0.2 draft — unstable until M4 freezes ABI v1.** Breaking changes are still
> allowed (noted in `CHANGELOG.md`); do not ship third-party plugins against v0.

Design: ADR 0004 and `docs/superpowers/specs/2026-12-01-m4-plugin-abi-v1-design.md`.
Headers: [`include/qkrellm/plugin.h`](../include/qkrellm/plugin.h) (C11) and
[`include/qkrellm/plugin.hpp`](../include/qkrellm/plugin.hpp) (optional C++20).

## Contract

1. A plugin is a shared object `<name>.so` (`name`: `[a-z0-9-]+`, how `qkrellm.conf`
   refers to it) exporting exactly one public symbol, `qk_plugin_entry`
   (`QK_PLUGIN_ENTRY_NAME`), returning a pointer to a static `qk_plugin_descriptor`.
2. Until the freeze the host accepts exactly the ABI version it was built with (0.2); any
   other version, a descriptor smaller than `qk_plugin_descriptor`, missing
   `id`/`name`/`version` or `create`/`sample`/`destroy`, or non-zero `flags` is refused with
   one warning, and startup continues without the plugin.
3. `create(host, config, &instance)`: declare the rows with `host->add_row()` (only here),
   top to bottom; `config` may be ignored in 0.2. A plugin whose `create` fails or declares
   no row is dropped with a warning.
4. `sample(instance)` is called every `period_ms` (rounded to whole sampling ticks, at least
   one): push each row's value with `host->push(row, value)` (only here; NaN = no value). A
   row not pushed, or every row when `sample` returns `QK_ERROR`, shows "--" for that round;
   10 failed rounds in a row are reported once.
5. `destroy(instance)` is called exactly once. Every call — `create`, `sample`, `destroy` and
   the host functions they use — happens on the host's main thread in 0.2: `sample` must not
   block (slow plugins come in a later 0.x).
6. Rows: `qk_row_desc` gives a label, a `qk_format` (number, percent of 0..1, °C, rpm,
   bytes, bytes/s, Hz, ms, dBm) and `QK_ROW_CHART` for a chart under the header, scaled to
   `chart_max` (0 = automatic). The host draws everything with the built-in panels, fonts
   and themes; metric ids are `plugin.<name>.<row index>`.
7. `host->plugin_dir()` is the directory the `.so` was loaded from (for data files).
8. Every struct starts with `uint32_t struct_size`. Before reading a field added in a later
   minor version, check `QK_HAS_FIELD(ptr, type, field)`.
9. Strings are UTF-8; the host copies what it keeps (labels). Descriptor strings must stay
   valid while the library is loaded.
10. Never let C++ exceptions, `longjmp`, or Qt objects cross the boundary.
    `qk::plugin::makeDescriptor<T>()` installs an exception firewall around `create` and
    `sample` for C++ plugins.
11. Plugins do not link Qt (enforced for the bundled C plugins by the
    `abi.*_has_no_cxx_or_qt` tests). They run in qkrellm's process: a crash in a plugin
    crashes qkrellm.

## Loading

Only plugins listed in `[plugins] enabled` are loaded (`docs/configuration.md`); with none
listed nothing is searched. Search path, first match wins: `$QKRELLM_PLUGIN_PATH`
(`:`-separated), `$XDG_DATA_HOME/qkrellm/plugins`, `<prefix>/<libdir>/qkrellm/plugins` next
to the installed binary. Libraries stay loaded until qkrellm exits.

## Versioning rules

| Change | Version bump | Allowed in v1+? |
|---|---|---|
| Append a field at the end of a struct | MINOR | yes |
| Add a new function pointer to `qk_host_api` (at the end) | MINOR | yes |
| Add an enum value | MINOR | yes (readers must handle unknown values) |
| Reorder/remove/retype a field, change semantics | MAJOR | only with an ADR |

Layout of each version is pinned by `_Static_assert`s in `tests/abi/abi_c11.c`.

## Bundled plugins

| Name | Shows |
|---|---|
| `cpufreq` | average CPU frequency, "P-cores" and "E-cores" on hybrid CPUs (else "CPU"), with charts scaled to `cpuinfo_max_freq` |

## Minimal plugin (C)

See [`plugins/example-c/hello.c`](../plugins/example-c/hello.c) (one row counting its
samples) and [`plugins/cpufreq/cpufreq.c`](../plugins/cpufreq/cpufreq.c).

## Minimal plugin (C++)

```cpp
#include <qkrellm/plugin.hpp>

class Hello {
public:
    Hello(const qk_host_api& host, const qk_config* /*config*/) : m_host(&host)
    {
        const qk_row_desc row{.struct_size = sizeof row, .format = QK_FORMAT_NUMBER,
                              .flags = 0, .reserved0 = 0, .label = "Hello", .chart_max = 0};
        m_row = host.add_row(host.host_ctx, &row);
    }
    qk_status sample()
    {
        m_host->push(m_host->host_ctx, m_row, ++m_count);
        return QK_OK;
    }

private:
    const qk_host_api* m_host;
    int32_t m_row = -1;
    double m_count = 0;
};

constinit const qk_plugin_descriptor kHello = qk::plugin::makeDescriptor<Hello>(
    "org.example.hello", "Hello", "1.0", "Counts its samples", /*periodMs=*/1000);
QK_DECLARE_PLUGIN_ENTRY(&kHello)
```

## Still to come in M4

Plugin options (`qk_config` accessors, Preferences pages), slow plugins on their own
thread, images, then the v1 freeze with the plugin licence exception (design, section 7).
