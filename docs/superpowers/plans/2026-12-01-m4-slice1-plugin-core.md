# M4 slice 1 — Plugin core (ABI v0.2, loader, rows, cpufreq) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** qkrellm loads the plugins enabled in `qkrellm.conf`, asks them for values at
their period and shows their rows (header + optional chart) in the configured stack
position; the first real plugin, `cpufreq`, shows P-core and E-core frequencies.

**Architecture:** The public C header grows to ABI v0.2 (descriptor with `sample`,
`period_ms`, `flags`; host API with `add_row`, `push`, `plugin_dir`). A new
`qkrellm_pluginhost` library finds and `dlopen`s plugins (`PluginLoader`) and wraps each
instance in a `core::Monitor` (`PluginMonitor`) whose rows are ordinary metrics; the layout
builder turns rows into `ui::PanelSpec`s. Config gains `[plugins] enabled` and
`plugin.<name>` entries in `order`.

**Tech Stack:** C11 (plugins, ABI tests), C++20, Qt 6 Core/Gui/Widgets (host), `dlopen`,
Qt Test, CMake presets (outputs under `/tmp/qkrellm`).

**Spec:** `docs/superpowers/specs/2026-12-01-m4-plugin-abi-v1-design.md` (6.1, 6.2, 6.3,
6.5 cpufreq, 6.6 slice 1, 6.7). Rules: `include/qkrellm/AGENTS.md`, skill `abi-change`.

## Global Constraints

- ABI stays **v0** until slice 5: `QK_ABI_VERSION_MAJOR 0`, `MINOR 2` here. Breaking
  changes vs v0.1 are allowed (CHANGELOG "Plugin ABI" note). The host accepts exactly
  major 0 / minor 2 (pre-freeze), and refuses anything else with one warning.
- `plugin.h` rules: C11 + C++20, fixed-width fields, `struct_size` first, explicit
  `reserved*` padding, no enum/bool/size_t fields; layout pinned in `tests/abi/abi_c11.c`.
- Plugins build only against `include/qkrellm` (never `src/`); a C plugin links neither
  Qt nor libstdc++ (`check-qt-modules.sh --forbid-cxx`).
- **No plugin enabled → no cost:** no `dlopen`, no file lookup, no thread; default window,
  startup and budget unchanged (A/B against `main`).
- A plugin `sample()` → `push` path allocates nothing on the host side (AllocProbe).
- `configVersion` stays 2. Plugin names: `[a-z0-9-]+` (file `<name>.so`).
- Out of scope here (later slices): options and `qk_config` accessors, Preferences pages
  (2); `QK_PLUGIN_SLOW`, threads, keeping instances across Apply (3); images and text rows
  (4); freeze, exception licence, AppImage (5).
- English code/docs; builds only under `/tmp/qkrellm`; Conventional Commits.

## Review Focus

1. An enabled plugin that is missing, not a valid `.so`, lacks `qk_plugin_entry`, has
   another ABI version or a descriptor with null `create`/`sample`/`destroy`/strings →
   one warning naming it, no rows, startup continues — Task 4.
2. `create()` returning an error or adding no rows → plugin dropped with a warning, no
   empty panel — Task 4.
3. `push` with an unknown row id, `add_row` after `create` returned, `sample()` returning
   `QK_ERROR` repeatedly → ignored / NaN for the round / one warning after 10 in a row,
   never a crash — Task 4.
4. `order` naming a plugin that is not enabled, an invalid name (`plugin.Foo/bar`), or the
   same plugin twice → warning, skipped; an enabled plugin absent from `order` → at the
   end — Task 3.
5. cpufreq on a non-hybrid CPU (no `cpu_core`/`cpu_atom`) → one "CPU" row; offline or
   unreadable CPUs excluded from the average; all unreadable → "--Hz" — Task 6.

---

### Task 1: ABI v0.2 header, C++ wrapper, example, ABI tests

**Files:** Modify `include/qkrellm/plugin.h`, `include/qkrellm/plugin.hpp`,
`plugins/example-c/hello.c`, `tests/abi/abi_c11.c`, `tests/abi/abi_cpp.cpp`.

**Interfaces — Produces (exact C names used by every later task):**
```c
#define QK_ABI_VERSION_MAJOR 0u
#define QK_ABI_VERSION_MINOR 2u
typedef enum qk_format { QK_FORMAT_NUMBER = 0, QK_FORMAT_PERCENT = 1 /* 0..1 */,
    QK_FORMAT_CELSIUS = 2, QK_FORMAT_RPM = 3, QK_FORMAT_BYTES = 4,
    QK_FORMAT_BYTES_PER_SECOND = 5, QK_FORMAT_HERTZ = 6, QK_FORMAT_MILLISECONDS = 7,
    QK_FORMAT_DBM = 8 } qk_format;
#define QK_ROW_CHART 0x1u                         /* qk_row_desc.flags */
typedef struct qk_row_desc { uint32_t struct_size; uint32_t format; uint32_t flags;
    uint32_t reserved0; const char* label; double chart_max; /* 0 = auto scale */ } qk_row_desc;
typedef struct qk_config qk_config;               /* opaque; accessors come in slice 2 */
typedef struct qk_host_api { uint32_t struct_size, abi_major, abi_minor, reserved0;
    void* host_ctx;
    void (*log)(void* host_ctx, qk_log_level level, const char* message);
    int32_t (*add_row)(void* host_ctx, const qk_row_desc* row);   /* id >= 0, or -1 */
    void (*push)(void* host_ctx, int32_t row, double value);      /* NaN = no value */
    const char* (*plugin_dir)(void* host_ctx); } qk_host_api;
typedef struct qk_plugin_descriptor { uint32_t struct_size, abi_major, abi_minor, reserved0;
    const char* id; const char* name; const char* version; const char* description;
    uint32_t period_ms; uint32_t flags; /* none defined yet; must be 0 */
    qk_status (*create)(const qk_host_api* host, const qk_config* config, void** out_instance);
    qk_status (*sample)(void* instance);
    void (*destroy)(void* instance); } qk_plugin_descriptor;
```
Contract comments in the header: `add_row` only inside `create`; `push` only inside
`sample`; `plugin_dir` valid until `destroy`; `config` may be ignored in v0.2.
`plugin.hpp`: `makeDescriptor<T>(id, name, version, description, periodMs)` where `T` has
`T(const qk_host_api&, const qk_config*)` and `qk_status sample() noexcept`-safe (the
firewall catches exceptions in `create` and `sample`, returning `QK_ERROR`).

- [ ] **Step 1:** Update `abi_c11.c`: v0.2 layout asserts on LP64 (`qk_row_desc` 32 bytes,
  `label` at 16, `chart_max` at 24; `qk_host_api` 56 bytes, `add_row` 32, `push` 40,
  `plugin_dir` 48; `qk_plugin_descriptor` 80 bytes, `description` 40, `period_ms` 48,
  `create` 56, `sample` 64, `destroy` 72 — verify with `offsetof` and pin what the
  compiler gives if a number differs, noting it), and a fake host whose `add_row`/`push`
  record calls: loading the example must add exactly one row ("Hello", NUMBER) and two
  `sample()` calls must push 1 then 2. `abi_cpp.cpp`: a `T` whose `sample` throws →
  `QK_ERROR`, no crash.
- [ ] **Step 2:** `cmake --build --preset dev && ctest --preset dev -R abi` → FAIL (compile).
- [ ] **Step 3:** Implement the header, wrapper, and `hello.c` (row "Hello", a counter).
- [ ] **Step 4:** `ctest --preset dev -R abi` → PASS, including
  `abi.c_plugin_has_no_cxx_or_qt`.
- [ ] **Step 5: Commit** `feat(abi)!: plugin ABI v0.2 — rows, push and sample`

### Task 2: Hertz and millisecond value formats

**Files:** Modify `src/ui/textformat.{h,cpp}`, `src/ui/panel.{h,cpp}`
(`ValueFormat::Hertz`, `ValueFormat::Milliseconds`), `src/core/metricregistry.h`
(`MetricUnit::Hertz`, `MetricUnit::Milliseconds`); test `tests/unit/tst_panels.cpp`.

**Interfaces — Produces:** `QStringView formatHertz(TextBuffer&, std::optional<float> hz)`,
`QStringView formatMilliseconds(TextBuffer&, std::optional<float> ms)`.

- [ ] **Step 1: Failing tests** (`formatsHertzAndMilliseconds`): Hz 586575000 → "587MHz",
  999.6e6 → "1.0GHz", 3.2e9 → "3.2GHz", 12.4e9 → "12GHz", NaN/nullopt → "--Hz",
  negative → "0MHz"; ms 0.34 → "0.3ms", 9.96 → "10ms", 12.4 → "12ms", 123456 → "9999ms",
  NaN → "--ms". `headersFitDefaultPanel`: `fits(u"P-cores", u"4.7GHz")`,
  `fits(u"E-cores", u"999MHz")`.
- [ ] **Step 2–4:** run (fail), implement (no allocation; rules: MHz below 999.5 MHz;
  GHz with one decimal below 10, integer from 10; ms one decimal below 10, integer up to
  9999), run (pass).
- [ ] **Step 5: Commit** `feat(ui): Hz and ms value formats`

### Task 3: `[plugins] enabled` and plugin entries in `order`

**Files:** Modify `src/core/config.{h,cpp}`; tests `tests/unit/tst_config.cpp`;
docs `docs/configuration.md` (section `[plugins]`, `plugin.<name>` in `order`).

**Interfaces — Produces:**
```cpp
namespace qk::core {
struct PluginPlacement {
    std::string name;                 ///< file basename, [a-z0-9-]+
    std::optional<PanelKind> after;   ///< built-in kind it follows; nullopt = top
};
// Config:
std::vector<PluginPlacement> plugins; ///< enabled plugins, stack order; default empty
[[nodiscard]] bool isValidPluginName(std::string_view name);
}
```
Reading: `[plugins] enabled` (list) gives the set; `order` entries `plugin.<name>` place
them after the preceding built-in kind (several after the same kind keep their order);
enabled but not in `order` → after the last kind of `order`, in `enabled` order. Writing:
`enabled` in placement order and `order` interleaving `plugin.<name>` entries; no
`[plugins]` group at all when `plugins` is empty (an untouched file stays untouched).

- [ ] **Step 1: Failing tests:** `pluginsDefaultEmpty`; `pluginPlacement`
  (`order=host, plugin.cpufreq, clock` + `enabled=cpufreq, moon` → cpufreq after Host,
  moon after the last kind); `pluginOrderWarnings` (`plugin.ping` not enabled, `plugin.Foo`,
  `plugin.cpufreq` twice → 3 warnings, skipped; `enabled=cpufreq, Bad/name` → 1 warning);
  `pluginRoundTrip` (save + load gives the same placements and `order` text
  `host, plugin.cpufreq, clock, ...`); the existing `unchangedRoundTrip` still writes no
  `[plugins]` group.
- [ ] **Step 2–4:** run (fail), implement, run (pass); `tst_preferences` still passes
  (the dialog copies `plugins` untouched).
- [ ] **Step 5: Commit** `feat(config): [plugins] enabled and plugin entries in order`

### Task 4: Plugin host library — loader and `PluginMonitor`

**Files:** Create `src/pluginhost/{CMakeLists.txt,pluginloader.h,pluginloader.cpp,pluginmonitor.h,pluginmonitor.cpp}`;
modify top-level `CMakeLists.txt`/`src/CMakeLists.txt` (add `qkrellm_pluginhost`: links
`qkrellm_core`, `${CMAKE_DL_LIBS}`; QtCore only), `plugins/CMakeLists.txt` (all plugins
output to `${CMAKE_BINARY_DIR}/plugins`); test `tests/unit/tst_pluginhost.cpp`
(`ENABLE_EXPORTS ON` for the allocation probe; env `QKRELLM_PLUGIN_PATH` =
`${CMAKE_BINARY_DIR}/plugins`).

**Interfaces — Produces:**
```cpp
namespace qk::pluginhost {
/// Finds and dlopens plugins by name; keeps every library loaded until destroyed.
/// Search: $QKRELLM_PLUGIN_PATH (':'-separated), $XDG_DATA_HOME/qkrellm/plugins,
/// <exe dir>/../<CMAKE_INSTALL_LIBDIR>/qkrellm/plugins (compile definition). Does nothing
/// until load() is called.
class PluginLoader {
public:
    struct Loaded { const qk_plugin_descriptor* descriptor; std::string dir; };
    /// nullptr + one warning ("qkrellm: plugin 'x': ...") when missing or invalid.
    const Loaded* load(const std::string& name);
};
/// One plugin instance as a Monitor. Metric ids "plugin.<name>.<row>"; label = row label.
class PluginMonitor final : public core::Monitor {
public:
    /// nullptr + warning if create() fails or adds no rows.
    static std::unique_ptr<PluginMonitor> create(const std::string& name,
        const PluginLoader::Loaded& plugin, core::MetricRegistry& registry,
        std::chrono::milliseconds tick);
    ~PluginMonitor() override;  // calls destroy()
    void sample() override;     // calls sample(); unpushed rows get NaN this round
    int periodTicks() const override; // max(1, round(period_ms / tick))
    struct Row { std::string label; qk_format format; bool chart; double chartMax;
                 core::MetricHandle metric; };
    const std::vector<Row>& rows() const;
};
}
```
Validation in `load`: entry symbol present; descriptor non-null, `struct_size >=
sizeof(qk_plugin_descriptor)`, `abi_major == 0 && abi_minor == 2`, `id`/`name`/`version`
non-null, `create`/`sample`/`destroy` non-null, `flags == 0`. Host callbacks are static
functions with `host_ctx = PluginMonitor*`; `add_row` outside `create` and `push` outside
`sample` or with a bad id → ignored (debug log once). Formats map to `ValueFormat`
(BYTES_PER_SECOND → Bytes, HERTZ → Hertz, MILLISECONDS → Milliseconds, unknown → Number
+ warning).

- [ ] **Step 1: Failing tests** (`tst_pluginhost`, loading `example-hello` and small test
  plugins built in `tests/unit/plugins/` — C files compiled as MODULEs: `bad-version`,
  `no-entry`, `null-sample`, `create-fails`, `no-rows`, `errors` (sample returns QK_ERROR,
  pushes after add_row-outside-create and to row 99)):
  `loadsExample` (one row "Hello", 2 samples → history 1, 2);
  `rejectsInvalidPlugins` (each bad plugin → nullptr, one warning via
  `QTest::ignoreMessage`); `missingPlugin`; `errorsGiveNaNAndOneWarning` (12 rounds →
  NaN each, exactly one warning); `periodTicks` (period 0 → 1, 2500 ms at 1 s → 3);
  `sampleDoesNotAllocate` (AllocProbe, 1000 samples of example → 0 calls);
  `nothingLoadedUntilAsked` (constructing a `PluginLoader` touches no file: path set to a
  nonexistent dir, no warning).
- [ ] **Step 2–4:** run (fail), implement, run (pass) — dev and asan.
- [ ] **Step 5: Commit** `feat(pluginhost): load plugins and sample them as monitors`

### Task 5: Layout and session wiring

**Files:** Modify `src/app/layout.{h,cpp}` (`buildLayout(..., pluginhost::PluginLoader*
plugins = nullptr)`; after building each kind, build the plugins placed after it, and
those with `after == nullopt` first; `LayoutResult::plugins` = names that produced rows),
`src/app/session.{h,cpp}` (member `pluginhost::PluginLoader m_plugins` declared **before**
`m_sampler`, so libraries outlive monitors), `src/app/CMakeLists.txt`; tests
`tests/unit/tst_layout.cpp`, `tests/unit/tst_session.cpp`.

Rows → `ui::PanelSpec{.label, .valueMetric = metric, .valueFormat, .series = chart ?
{{metric, theme.seriesPrimary}} : {}, .chartScale = chartMax > 0 ? Fixed : Auto,
.chartMaximum = chartMax}`.

- [ ] **Step 1: Failing tests:** `tst_layout::pluginRows` (config `plugins = {{"example-hello",
  PanelKind::Host}}` → panel "Hello" right after the host panel, `result.plugins ==
  {"example-hello"}`); `defaultConfigLoadsNoPlugin` (default config + a loader → loader
  never searched: no warning even with an empty path); `configBuiltLayoutDoesNotAllocate`
  gains the example plugin. `tst_session::applyKeepsPluginRows` (Apply with the plugin
  enabled → panel still there, history kept through the registry).
- [ ] **Step 2–4:** run (fail), implement, run (pass).
- [ ] **Step 5: Commit** `feat(app): plugin rows in the panel stack`

### Task 6: cpufreq plugin

**Files:** Create `plugins/cpufreq/{CMakeLists.txt,cpufreq.c}`; fixture
`tests/fixtures/sys/linux-6.18-x86_64-20cpu/devices/` (this laptop: `cpu_core/cpus`,
`cpu_atom/cpus`, `system/cpu/present`, `system/cpu/cpu{0..19}/cpufreq/{cpuinfo_avg_freq,scaling_cur_freq}`;
`tests/fixtures/capture-sys.sh` extended); test cases in `tests/unit/tst_pluginhost.cpp`.

Behaviour (spec 6.5): root `"/sys"`, overridable by env `QKRELLM_CPUFREQ_SYSFS` (tests).
CPU lists ("0-11", "0-3,8-11") parsed in the plugin. Hybrid → rows "P-cores", "E-cores"
(HERTZ, `QK_ROW_CHART`, auto scale); otherwise one row "CPU" over `system/cpu/present`.
Per CPU: `cpuinfo_avg_freq` if it opens, else `scaling_cur_freq` (kHz × 1000 → Hz); fds
opened in `create`, `pread` each sample, no allocation in `sample`; unreadable CPUs left
out of the group average; none readable → NaN. `period_ms` 1000. Description:
"CPU frequency (P-cores and E-cores on hybrid CPUs)".

- [ ] **Step 1: Failing tests:** `cpufreqHybridFixture` (fixture root → rows
  "P-cores", "E-cores"; values = averages of the fixture files, computed in the test);
  `cpufreqNonHybrid` (temp tree with `present` "0-1" and two `scaling_cur_freq` →
  one "CPU" row, mean); `cpufreqUnreadable` (temp tree, no freq files → NaN);
  `cpufreqDoesNotAllocate` (AllocProbe over 100 samples, host side + plugin);
  `abi.c_plugin_has_no_cxx_or_qt` also runs on `cpufreq.so`.
- [ ] **Step 2–4:** run (fail), implement, run (pass).
- [ ] **Step 5:** real run with `--config` enabling cpufreq after `cpu` (Xvfb screenshot):
  "P-cores x.xGHz" / "E-cores x.xGHz" with charts.
- [ ] **Step 6: Commit** `feat(plugins): cpufreq — P-core and E-core frequency`

### Task 7: Docs, budget, reviews

**Files:** `docs/plugin-api.md` (v0.2 contract: rows, push, period, threading = main
thread only in v0.2, errors, search path, cpufreq as the example), `docs/configuration.md`
(Task 3 text, `QKRELLM_PLUGIN_PATH`), `docs/architecture.md` (Plugins section),
`docs/resource-budget.md`, `docs/roadmap.md` (M4 slice 1), `CHANGELOG.md` (Added +
"Plugin ABI 0.2" note), `README.md` if it lists features.

- [ ] **Step 1:** `benchmarks/measure.sh` A/B default vs `main` (3 rounds × 2 × 40 s) —
  same within noise; cpufreq enabled — record (and the per-read cost of
  `cpuinfo_avg_freq` vs `scaling_cur_freq`).
- [ ] **Step 2:** `scripts/lint.sh`, `ctest` on dev, asan, release.
- [ ] **Step 3: Commit** `docs: plugin ABI v0.2, [plugins], cpufreq; budget`
- [ ] **Step 4:** reviews: `abi-guardian` (header/ABI tests/plugins), then a fresh opus
  whole-branch review; fix, report.
