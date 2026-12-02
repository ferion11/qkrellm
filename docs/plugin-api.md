# Plugin API

> **Status: v1.0 — stable** (ADR 0017). From here on the ABI only grows compatibly (minor
> versions); a plugin built for 1.0 keeps working with every 1.x qkrellm.

Design: ADR 0004, ADR 0017 and `docs/superpowers/specs/2026-12-01-m4-plugin-abi-v1-design.md`.
Headers: [`include/qkrellm/plugin.h`](../include/qkrellm/plugin.h) (C11) and
[`include/qkrellm/plugin.hpp`](../include/qkrellm/plugin.hpp) (optional C++20).

## Contract

1. A plugin is a shared object `<name>.so` (`name`: `[a-z0-9-]+`, how `qkrellm.conf`
   refers to it) exporting exactly one public symbol, `qk_plugin_entry`
   (`QK_PLUGIN_ENTRY_NAME`), returning a pointer to a static `qk_plugin_descriptor`.
2. Versions: the descriptor says which ABI the plugin was built for. A 1.x qkrellm loads
   any plugin with `abi_major` 1, whatever its `abi_minor`; structs may be bigger than in
   1.0 (a later minor appended fields) but not smaller. Another major (0.x plugins
   included), a descriptor smaller than in 1.0, missing `id`/`name`/`version` or
   `create`/`sample`/`destroy`, unknown `flags` bits or non-zero reserved fields are
   refused with one warning, and startup continues without the plugin. A plugin built for
   a later minor than its host must check `QK_HAS_FIELD(host, qk_host_api, fn)` before
   calling a host function added after 1.0 (`plugins/example-c/hello.c` shows how), and
   gate on `host->abi_minor >= N` before using a row flag, format or option type added in
   1.N: a 1.0 host refuses unknown *required* flag bits (bits 0–15 of the descriptor and
   row flags; bits 16–31 are advisory and ignored when unknown, `QK_FLAGS_REQUIRED`), shows
   an unknown format as a plain number (but refuses an `image_width` on it), and drops an
   option of an unknown type with a warning. Reserved fields stay 0/NULL in all of 1.x.
   When the same plugin name is found more than once on the search path, the first build
   for ABI 1.x is used: a build for another major (an old 0.x copy in
   `~/.local/share/qkrellm/plugins`, say) is skipped with a warning naming its path.
3. `create(host, config, &instance)` returns a `qk_status` as `int32_t` (anything other
   than `QK_OK` is a failure; `QK_UNSUPPORTED` means "not on this system"): set a non-NULL
   instance and declare the rows with `host->add_row()` (only here), top to bottom.
   `config` (see Options) is valid only during the call. A `create` that fails
   (or returns `QK_OK` with a NULL instance) must free what it made: `destroy` is not
   called; a plugin without rows is dropped. Either is reported with a warning, and rows
   added before the failure leave nothing behind.
4. `sample(instance)` (an `int32_t` `qk_status`) is called on the first sampling tick after
   `create`, then every `period_ms` (rounded to whole ticks, at least one): push each row's value with `host->push(row, value)`
   (only here; NaN or infinite = no value; values are kept as floats, out-of-range ones
   clamped; the first push of a row in a round wins). A row not pushed, or every row when
   `sample` returns `QK_ERROR` (or a C++ exception escapes it), shows "--" for that round;
   10 failed rounds in a row are reported once.
5. `destroy(instance)` is called exactly once for every successful `create` (except for an
   abandoned slow plugin, below). `create` and `destroy` run on the host's main thread, and
   so does `sample` unless the descriptor sets `QK_PLUGIN_SLOW`. Host functions must be
   called only from the thread inside `create`/`sample`: calls from a plugin's own threads,
   `add_row` outside `create` and `push`/`set_*` outside `sample` are ignored (one warning
   each). The exception is `log`, which may be called from any thread until `destroy`.
   Every host function pointer within `host->struct_size` is non-NULL.
6. Threads. A plain `sample` runs on the main thread between paints: it must not block.
   A plugin whose `sample` may block (network, name resolution, slow devices) sets
   `QK_PLUGIN_SLOW`: the host then gives the instance a thread of its own and calls `sample`
   there, never concurrently with itself. Its values are published at the first sampling
   tick after `sample` returns. When a round comes due while the previous `sample` still
   runs, that round is skipped and its rows show "--" (no queue); a `sample` still running
   after 30 s is reported once. Destroying the instance (Apply with new options, disabling
   it, quitting) waits at most 2 s for a running `sample`; after that the instance is
   abandoned with one warning: `destroy` is never called and the library stays loaded, so
   the late `sample` can still return safely. That late `sample` may run while a new
   instance of the same plugin is created and sampled, so state shared between instances
   (globals, statics) must be thread-safe. Apply keeps a running instance (and its
   history) when its own options did not change.
7. Rows: `qk_row_desc` gives a `key` (`[a-z0-9-]+`, unique in the plugin, kept across
   versions: the row's history is stored under `plugin.<name>.<key>`), a label, a
   `qk_format` (number, percent of 0..1, °C, rpm, bytes, bytes/s, Hz, ms, dBm) and
   `QK_ROW_CHART` for a chart under the header, scaled to `chart_max`; 0 = automatic (0..1
   for percent, the byte scale for bytes, otherwise a 1-2-5 scale labelled in the row's
   format). `reserved0` must be 0 and unknown flags are refused. The host draws everything
   with the built-in panels, fonts and themes.
   Two formats carry no value history (no chart, `push` ignored): `QK_FORMAT_TEXT`, whose
   value is the text the plugin sets with `host->set_text(row, utf8)`, and
   `QK_FORMAT_IMAGE`, a picture of `image_width × image_height` logical px (1–256 each;
   0 for other formats) drawn centred in its own row. `set_text` on any other row replaces
   its label ("" restores the declared one). Text is copied, cut to 31 UTF-16 units on a
   code point (invalid UTF-8 shows as U+FFFD) and kept until set again; it costs no
   allocation. Pictures come as a PNG file in memory (`set_image_png`, at most 1 MiB) or
   raw pixels (`set_image_rgba`: R, G, B, A bytes, straight alpha; both 1–1024 px a side,
   `stride` bytes per line, 4 × width to 64 KiB; the host reads `stride × (height − 1) +
   4 × width` bytes during the call); a PNG must also be at most 1024 px a side, as its
   header says. Pictures are copied, kept until replaced, and decoded and scaled by the
   host once per change, so send one only when the picture changes. Like `push`, these
   calls are allowed only inside `sample`; unlike `push` (the first value of a round
   wins), the last `set_text`/`set_image_*` of a round wins, and they apply even when
   `sample` returns `QK_ERROR`. Every row needs a label, picture rows too (it names the
   row in Preferences and the `labels` option). `set_text` on a row also replaces a label
   the user set with `labels`.
8. `host->plugin_dir()` is the absolute directory the `.so` was loaded from (for data
   files), valid until `destroy`.
9. Every struct starts with `uint32_t struct_size`. Before reading a field added in a later
   minor version, check `QK_HAS_FIELD(ptr, type, field)`.
10. Strings are UTF-8; the host copies what it keeps (labels, keys). Descriptor strings must
   stay valid while the library is loaded; `description` may be NULL.
   Enums only name values: fields and signatures use fixed-width integers (an enum's size
   depends on flags such as `-fshort-enums`), and 8-byte fields precede pointers so the
   layout is the same on 32- and 64-bit (pinned for both in `tests/abi/abi_c11.c`).
11. Never let C++ exceptions, `longjmp`, or Qt objects cross the boundary.
    `qk::plugin::makeDescriptor<T>()` installs an exception firewall around `create` and
    `sample` for C++ plugins.
12. Plugins do not link Qt (enforced for the bundled C plugins by the
    `abi.*_has_no_cxx_or_qt` tests). They run in qkrellm's process: a crash in a plugin
    crashes qkrellm.

## Options

A plugin lists its options in `descriptor->options`, an array of `option_count` (at most
`QK_MAX_OPTIONS`, 64) pointers to `qk_option` — pointers, so that `qk_option` can grow in a
later minor version. Each has a `key` (`[a-zA-Z0-9]+` in ASCII, not starting with `qk`:
that prefix is kept for future host keys), a label, a type — `QK_OPTION_BOOL`, `INT` with
`min`/`max` within the int32 range (0 and 0 for the other types), `STRING`, `STRING_LIST`
of `name[=label]` items whose names and labels cannot contain `,` or `=` — and
`default_value` written as in `qkrellm.conf`. The host:

- validates the declarations (an invalid one, or one named like the host's own keys
  `interval`, `chart`, `chartHeight`, `labels`, is ignored with a warning);
- reads `[plugin.<name>]` (a missing value is the default; a bad one the default plus a
  warning);
- passes a `qk_config` to `create()`, read with `host->config_bool/int/string` and
  `config_list_count/name/label` — only during `create()` (outside it, or for a key that is
  not a declared option of that type, they answer `QK_ERROR`, NULL or -1; a plugin then
  uses its own default, which also covers an option this host does not understand). The
  config is never NULL from the host, and is read from `create()`'s thread only;
- applies its own keys to the plugin's rows: `interval` (seconds, overrides `period_ms`),
  `chart`, `chartHeight` (0 or 4–200) and `labels` (`row-key=label`); future host keys
  will start with `qk`;
- builds the plugin's preferences page from the declarations; Apply creates the plugin
  again with the new values (history kept for rows whose key and format stay the same; a
  row whose format changed starts a new history).

`plugin.hpp` wraps the accessors in `qk::plugin::Config` and takes the options in
`makeDescriptor`.

## Loading

Only plugins listed in `[plugins] enabled` are loaded (`docs/configuration.md`); with none
listed nothing is searched. Search path, first match wins: `$QKRELLM_PLUGIN_PATH`
(`:`-separated), `$XDG_DATA_HOME/qkrellm/plugins`, `<prefix>/<libdir>/qkrellm/plugins` next
to the installed binary. Libraries stay loaded until qkrellm exits; a plugin that was
missing or invalid is looked for again at the next Apply.

Opening the Preferences window lists the installed plugins: every `<name>.so` on the search
path (the first one of each name, like loading) is `dlopen`ed, its descriptor read and the
library `dlclose`d again. Its constructors and `qk_plugin_entry()` therefore run then too:
keep them free of side effects.

## Versioning rules

| Change | Version bump | Allowed in v1+? |
|---|---|---|
| Append a field at the end of a struct | MINOR | yes |
| Add a new function pointer to `qk_host_api` (at the end) | MINOR | yes |
| Add an enum value | MINOR | yes (readers must handle unknown values) |
| Reorder/remove/retype a field, change semantics | MAJOR | only with an ADR |

The 1.0 layout is pinned by `_Static_assert`s in `tests/abi/abi_c11.c` (32- and 64-bit),
and the host's 1.0 sizes in `src/pluginhost/abisizes.h`. Fields added later are marked
"since 1.N" in `plugin.h`.

## Licence

`plugin.h` and `plugin.hpp` are GPL-3.0-or-later **with the qkrellm plugin exception**
(SPDX `GPL-3.0-or-later WITH AdditionRef-qkrellm-plugin-exception`,
`LICENSES/AdditionRef-qkrellm-plugin-exception.txt`, ADR 0017): a plugin that interacts with
qkrellm only through these headers may be distributed under any licence. qkrellm itself,
modified versions of it, and code copied from the rest of qkrellm — the bundled plugins
included — stay GPL-3.0-or-later. The example plugin (`plugins/example-c/`) and the
snippets on this page are 0BSD: start a plugin from them freely. (The exception's wording is the project's own and is not legal
advice.)

## Bundled plugins

| Name | Shows |
|---|---|
| `moon` | the moon's phase computed from the date: a 48 px picture (32 frames in `<plugins>/moon/`, drawn by the plugin when missing) and "Moon  64%" ("New", "Full"); option `southern` (mirrored view); every hour |
| `ping` | round-trip time to the hosts of option `hosts` (`name=label` items), ICMP echo without privileges, `QK_PLUGIN_SLOW`; option `timeout` (ms) |
| `cpufreq` | average CPU frequency, "P-cores" and "E-cores" on hybrid CPUs (else "CPU"), with charts scaled to `cpuinfo_max_freq`; option `maximum`: the fastest core instead |

They are built and installed into `<libdir>/qkrellm/plugins` by default. Packagers can leave
any of them out with `-DQKRELLM_PLUGIN_CPUFREQ=OFF`, `-DQKRELLM_PLUGIN_MOON=OFF` or
`-DQKRELLM_PLUGIN_PING=OFF` (the live Gentoo ebuild maps them to the `cpufreq`, `moon` and
`ping` USE flags). `-DQKRELLM_INSTALL_EXAMPLES=OFF` (USE `-examples`) keeps `example-hello.so`
out of the install; it is still built, because the ABI tests load it.

## Minimal plugin (C)

See [`plugins/example-c/hello.c`](../plugins/example-c/hello.c) (one row counting its
samples; 0BSD, a template for your own) and [`plugins/cpufreq/cpufreq.c`](../plugins/cpufreq/cpufreq.c)
(GPL).

## Minimal plugin (C++)

```cpp
#include <qkrellm/plugin.hpp>

class Hello {
public:
    Hello(const qk_host_api& host, const qk_config* /*config*/) : m_host(&host)
    {
        const qk_row_desc row{.struct_size = sizeof row, .format = QK_FORMAT_NUMBER,
                              .flags = 0, .reserved0 = 0, .chart_max = 0, .label = "Hello",
                              .key = "count", .image_width = 0, .image_height = 0};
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

## Not in 1.0

Mouse interaction with plugin rows (clicks, scroll), out-of-process plugins and drawing
by the plugin itself are not part of the ABI; the first could come as a minor version
(design, section 3).
