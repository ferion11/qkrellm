# M4 slice 2 — Plugin options and Preferences Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A plugin declares its options; the user sets them in `[plugin.<name>]` of
`qkrellm.conf` or on a page the Preferences window builds from the declaration; Apply
recreates the plugin with the new values. Every plugin also gets `interval`, `chart`,
`chartHeight` and `labels` from the host; cpufreq gains a "fastest core" option.

**Architecture:** ABI v0.3 appends an option schema to the descriptor (`qk_option`) and
config accessors to the host API. `core::Config` keeps each plugin's settings as raw text
(validated only against the schema, which needs the plugin). `pluginhost::PluginOptions`
validates them, implements `qk_config` and applies the reserved keys. A discovery pass
(only when Preferences opens) lists the installed plugins and their schemas for the
dialog; plugins join the existing panel-order list (checked = enabled) and get one
generated page each.

**Tech Stack:** C11 (ABI, plugins), C++20, Qt 6 Core/Gui/Widgets, Qt Test, CMake presets
(outputs under `/tmp/qkrellm`).

**Spec:** `docs/superpowers/specs/2026-12-01-m4-plugin-abi-v1-design.md` §6.4 (and 6.1,
6.5 cpufreq). Rules: `include/qkrellm/AGENTS.md`, skill `abi-change`.

## Global Constraints

- ABI **v0.3** (`QK_ABI_VERSION_MINOR 3`, still pre-freeze; the host accepts exactly 0.3).
  Layout rules: fixed-width fields, 8-byte scalars before pointers, `struct_size` first,
  no enums in fields or signatures; pins for 32- and 64-bit in `tests/abi/abi_c11.c`.
- Bad option values → the default + one warning naming plugin and key; never fail startup.
- `configVersion` stays 2; `[plugin.<name>]` sections are kept (also for disabled or
  missing plugins, and keys the plugin does not declare), like unknown keys elsewhere.
- No plugin enabled → still no lookup at startup (discovery runs only when Preferences
  opens, like the device scan).
- Reserved keys (the host's, never declared by a plugin): `interval` (seconds, 1–3600,
  overrides `period_ms`), `chart` (bool, default true: charts of rows that have one),
  `chartHeight` (px 0–200, 0 = the theme's), `labels` (list `key=label`, replaces row
  labels). A plugin declaring one of them → that option is ignored with a warning.
- Out of scope: slow plugins/threads, keeping instances across Apply (slice 3), images
  (slice 4), freeze (slice 5).

## Review Focus

1. A hand-edited `[plugin.x]` with a wrong type (`maximum=yes please`, `interval=0`,
   `interval=99999`, an unknown key) → default + one warning each, unknown keys kept on
   save — Tasks 2 and 3.
2. A plugin whose schema is broken (NULL key, duplicate key, INT default outside min/max,
   unknown type, reserved key) → those options dropped with a warning, the plugin still
   loads — Task 2.
3. Preferences with a configured plugin that is not installed → it stays in the order list
   (checked, "(not found)"), its settings survive OK — Task 4.
4. `labels=p-cores=Fast, nonexistent=X` → the P-cores row is "Fast", the unknown key is
   reported once — Task 3.
5. Unchecking a plugin and pressing OK → `[plugins] enabled` loses it, its
   `[plugin.<name>]` section stays — Task 4.

---

### Task 1: ABI v0.3 — option schema and config accessors

**Files:** `include/qkrellm/plugin.h`, `include/qkrellm/plugin.hpp`,
`plugins/example-c/hello.c` (one INT option `step`, 1–100, default 1: the counter's
increment), `tests/abi/abi_c11.c`, `tests/abi/abi_cpp.cpp`.

**Interfaces — Produces:**
```c
#define QK_ABI_VERSION_MINOR 3u
typedef enum qk_option_type { QK_OPTION_BOOL = 0, QK_OPTION_INT = 1, QK_OPTION_STRING = 2,
    QK_OPTION_STRING_LIST = 3 } qk_option_type;      /* passed as uint32_t */
typedef struct qk_option {
    uint32_t struct_size; uint32_t type; int64_t min; int64_t max;   /* INT only */
    const char* key;        /* [a-zA-Z0-9]+ as in qkrellm.conf, not a reserved key */
    const char* label;      /* for the preferences, UTF-8 */
    const char* default_value; /* as written in qkrellm.conf: "true", "5", "a, b=c" */
    const char* reserved1;  /* NULL; keeps the 32-bit size a multiple of 8 (i686 = armv7) */
} qk_option;
/* qk_plugin_descriptor, appended after destroy: */
const qk_option* options; uint32_t option_count; uint32_t reserved1;
/* qk_host_api, appended after plugin_dir (all valid only during create(); a key that is
   not a declared option of that type -> QK_ERROR / NULL / -1): */
int32_t (*config_bool)(const qk_config* config, const char* key, int32_t* out);
int32_t (*config_int)(const qk_config* config, const char* key, int64_t* out);
const char* (*config_string)(const qk_config* config, const char* key);
int32_t (*config_list_count)(const qk_config* config, const char* key);
const char* (*config_list_name)(const qk_config* config, const char* key, int32_t index);
const char* (*config_list_label)(const qk_config* config, const char* key, int32_t index);
                                                   /* "" when the item has no label */
```
`plugin.hpp`: `makeDescriptor<T>(..., periodMs, const qk_option* options = nullptr,
std::uint32_t optionCount = 0)`; `class Config` wrapping the accessors
(`std::optional<bool> boolean(key)`, `std::optional<std::int64_t> integer(key)`,
`const char* string(key)`, `int listCount(key)`, `const char* listName(key, i)`,
`const char* listLabel(key, i)`).

- [ ] **Step 1:** `abi_c11.c`: pins for `qk_option` (LP64: 56 bytes, `min` 8, `max` 16,
  `key` 24, `label` 32, `default_value` 40; ILP32: 40, key 24), the new descriptor size
  (LP64 96: `options` 80, `option_count` 88; ILP32 64) and host API (LP64 104,
  `config_bool` 56 … `config_list_label` 96; ILP32 60) — pin what the compiler gives if
  a number differs and say so in the commit; the fake host gives `step` = 5 and expects
  pushes 5 then 10. `abi_cpp.cpp`: `Config` reads a fake config. Verify the 32-bit pins
  with `clang --target=i686-linux-gnu/armv7a-linux-gnueabihf -ffreestanding` as in slice 1.
- [ ] **Step 2–4:** run (fail), implement, run (`ctest --preset dev -R abi` pass).
- [ ] **Step 5: Commit** `feat(abi)!: plugin ABI v0.3 — option schema and config accessors`

### Task 2: Plugin settings in the configuration and their validation

**Files:** `src/core/config.{h,cpp}` (raw settings), create
`src/pluginhost/pluginoptions.{h,cpp}`; tests `tests/unit/tst_config.cpp`,
`tests/unit/tst_pluginhost.cpp` (+ a test plugin variant `options` with a broken schema).

**Interfaces — Produces:**
```cpp
namespace qk::core {
/// [plugin.<name>] as written: key -> text (lists joined with ", "). Kept for every plugin.
using PluginSettings = std::map<std::string, std::string>;
// Config:
std::map<std::string, PluginSettings> pluginSettings;
}
namespace qk::pluginhost {
/// The validated options of one instance; also the qk_config the plugin reads.
class PluginOptions {
public:
    /// Schema from the descriptor (bad entries dropped with a warning) + raw settings
    /// (bad values -> default + warning). Reserved keys parsed here too.
    PluginOptions(const std::string& plugin, const qk_plugin_descriptor& descriptor,
                  const core::PluginSettings& settings);
    const qk_config* config() const;                    // for create()
    std::optional<int> intervalSeconds() const;         // reserved "interval"
    bool chart() const;                                 // reserved "chart", default true
    int chartHeight() const;                            // reserved, 0 = theme
    std::string labelFor(const std::string& rowKey, const std::string& fallback) const;
    static void install(qk_host_api& host);             // sets the config_* pointers
};
}
```
Reading: every `[plugin.<name>]` group (`name` valid) → `pluginSettings[name]` (lists via
`readList` joined with ", "). Writing: each entry of `pluginSettings` written back key by
key (keys of the file that are not in the map stay, as QSettings keeps them).

- [ ] **Step 1: Failing tests** — `tst_config::pluginSettingsRoundTrip` (`[plugin.ping]
  hosts="1.1.1.1, 192.168.0.1=router"`, `interval=5`, `junk=x` → read and written back
  unchanged; a section for a plugin not enabled is kept); `tst_pluginhost`:
  `optionsValidated` (example `step=7` → 7; `step=0`, `step=abc` → 1 + one warning each),
  `optionsReserved` (`interval=0`/`99999` → nullopt + warning; `chart=false`;
  `chartHeight=12`; `labels=count=Ticks, bogus=X` → label "Ticks", one warning),
  `brokenSchemaDropped` (variant `options`: NULL key, duplicate key, default outside
  min/max, unknown type, key `interval` → each dropped with a warning; the valid one
  works), `accessorsOutsideCreate` (after create, `config_int` → QK_ERROR: config is
  only valid during create).
- [ ] **Step 2–4:** run (fail), implement, run (pass).
- [ ] **Step 5: Commit** `feat(pluginhost): plugin options from [plugin.<name>]`

### Task 3: Options reach the plugin and its rows

**Files:** `src/pluginhost/pluginmonitor.{h,cpp}` (`create(plugin, registry, tick,
const core::PluginSettings&)`, `Row::chartHeight`, labels and `chart` applied, interval →
`periodTicks`), `src/app/layout.cpp` (passes `config.pluginSettings[name]`, uses
`row.chartHeight`), `plugins/cpufreq/cpufreq.c` (BOOL option `maximum`, label "Show the
fastest core instead of the average", default false); tests `tst_pluginhost.cpp`,
`tst_layout.cpp`.

- [ ] **Step 1: Failing tests** — `exampleStepOption` (settings `step=5` → pushes 5, 10);
  `intervalOverridesPeriod` (`interval=10` at a 1 s tick → `periodTicks() == 10`);
  `chartAndLabels` (cpufreq fixture with `chart=false`, `labels=p-cores=P` → rows without
  chart, first label "P"); `cpufreqMaximum` (fixture, `maximum=true` → the largest file
  value of each group); `tst_layout::pluginChartHeight` (`chartHeight=12` → the plugin
  panel's chart is 12 px high).
- [ ] **Step 2–4:** run (fail), implement, run (pass).
- [ ] **Step 5: Commit** `feat(plugins): options, interval, chart and labels for plugins; cpufreq maximum`

### Task 4: Discovery and Preferences

**Files:** `src/core/devicecatalog.h` (`struct PluginInfo { std::string name, title,
description; std::vector<OptionInfo> options; }`, `OptionInfo { std::string key, label;
int type; std::int64_t min, max; std::string defaultValue; }` — plain data, no ABI types;
`DeviceCatalog::plugins`), `src/pluginhost/pluginloader.{h,cpp}` (`static
std::vector<core::PluginInfo> discover()`: list every `*.so` with a valid name on the search
path, first match per name, `dlopen` + validate + copy + `dlclose`; invalid ones skipped
with a debug log), `src/app/session.cpp` (`openPreferences`: catalog gets
`PluginLoader::discover()`), `src/ui/preferencesdialog.{h,cpp}`; test
`tests/unit/tst_preferences.cpp`.

Dialog: the order list gains one item per plugin (found or configured), data
`"plugin.<name>"`, title = descriptor name (or `<name> (not found)`), checked = enabled;
configured ones where they are, the others at the end, unchecked. `config()` rebuilds
`order` (kinds) and `plugins` (checked plugin items, `after` = the kind above, nullopt at
the top). One page per plugin item: description, the reserved options (interval spin box
with "plugin default" at 0, chart check box, chart height spin box, labels line edit), then
one widget per schema option (BOOL check box, INT spin box with min/max, STRING line edit,
STRING_LIST line edit with "a, b=label"); values start from the configured text or the
default, and only values that differ from the plugin's default are written to
`pluginSettings` (others removed from the map, so defaults can change later).

- [ ] **Step 1: Failing tests** (fake catalog with `PluginInfo{"cpufreq", ...,
  options {maximum BOOL}}`): `pluginsInOrderList` (enabled plugin after `cpu` → item right
  after the CPU item, checked; a found but disabled one at the end, unchecked);
  `enablingPlacesAfterItemAbove` (check it, move it under "Memory" → `plugins ==
  {{"cpufreq", Mem}}`); `pluginPageWritesOnlyChanges` (tick `maximum` → settings
  `{"maximum": "true"}`; untick → key removed; `chartHeight` 12 → "12"); `missingPluginKept`
  (configured `ping` with settings, not in the catalog → item "(not found)", OK keeps
  placement and settings); `discoverListsBuiltPlugins` (`tst_pluginhost`:
  `PluginLoader::discover()` with QKRELLM_PLUGIN_PATH → contains cpufreq with option
  `maximum`, not the broken test plugins).
- [ ] **Step 2–4:** run (fail), implement, run (pass).
- [ ] **Step 5:** screenshot of the Preferences page of cpufreq (offscreen grab of the
  dialog, as the existing preference tests do).
- [ ] **Step 6: Commit** `feat(ui): plugins in Preferences — order, enable, generated option pages`

### Task 5: Docs, budget, reviews

**Files:** `docs/plugin-api.md` (options, accessors, reserved keys, contract updates),
`docs/configuration.md` (`[plugin.<name>]`, reserved keys, cpufreq `maximum`),
`docs/roadmap.md`, `CHANGELOG.md` (Added + Plugin ABI 0.3).

- [ ] **Step 1:** A/B default vs `main` (startup and idle must not change: discovery only
  in Preferences); cpufreq with options — record only if it differs from slice 1.
- [ ] **Step 2:** `scripts/lint.sh`, `ctest` dev/asan/release, the no-plugins build.
- [ ] **Step 3: Commit** `docs: plugin options; budget`
- [ ] **Step 4:** `abi-guardian` review, then a fresh opus whole-branch review; fix, report.
