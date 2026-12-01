# M4 slice 3 — Slow plugins, instances kept across Apply, ping — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A plugin can declare that its `sample()` may block; the host then calls it on a
thread of the plugin's own, so the window never waits on it. Apply recreates a plugin only
when its own options or its enabled state changed. The **ping** plugin shows the
round-trip time to configurable hosts with unprivileged ICMP.

**Architecture:** ABI v0.4 adds the descriptor flag `QK_PLUGIN_SLOW`. Everything the plugin
can reach through `qk_host_api` (name, rows' staging values, phase, sampling thread) moves
into a heap `PluginContext`, so a sample stuck past shutdown can be abandoned safely: push
always writes to the context's preallocated staging, and the monitor publishes staging to
the `MetricRegistry` on the main thread — right after `sample()` for normal plugins, at the
next tick for slow ones (a worker `std::thread` per slow instance, mutex + condition
variable, no queue). A new `PluginInstances` (owning the `PluginLoader`) keeps instances
between layout rebuilds, keyed by name and compared by settings; the `Sampler` holds its
monitors as `shared_ptr` so a rebuild releases them without destroying kept instances.

**Tech Stack:** C11 (ABI, plugins), C++20 (`std::thread`, `std::mutex`,
`std::condition_variable`), Qt 6 Core/Gui/Widgets, Qt Test, CMake presets (outputs under
`/tmp/qkrellm`).

**Spec:** `docs/superpowers/specs/2026-12-01-m4-plugin-abi-v1-design.md` §6.2 (threading
contract), §6.4 (Apply), §6.5 (ping), §6.7. Rules: `include/qkrellm/AGENTS.md`, skill
`abi-change`.

## Global Constraints

- ABI **v0.4** (`QK_ABI_VERSION_MINOR 4`, still pre-freeze; the host accepts exactly 0.4).
  `QK_PLUGIN_SLOW 0x1u` is the only defined descriptor flag; other bits are refused.
- No plugin enabled → no lookup, no thread (a thread exists only per enabled slow plugin).
- `create`, `destroy`, `add_row`: main thread. `sample` and its `push`/`log`: main thread for
  normal plugins, the instance's worker for slow ones; never concurrently for one instance.
- Slow plugin rounds: each due round yields exactly one history entry per row — the
  finished sample's values (NaN for rows not pushed, all NaN on `QK_ERROR`), or all NaN
  when the round is skipped because the previous `sample()` is still running. Values are
  published on the main thread at the first tick after `sample()` returns. The first round
  is due on the first tick after creation.
- A `sample()` running longer than 30 s → one warning per stuck sample. Destroying a slow
  instance waits at most 2 s; then the thread is detached and the context, instance and
  library are leaked on purpose (kept reachable in a static list: no LeakSanitizer report),
  with one warning. No `destroy()`, no `dlclose()` for it.
- Zero allocation: normal `sample()` → `push` → publish allocates nothing; the slow path's
  tick (publish, skip, start) allocates nothing either.
- Apply recreates an instance only when its `[plugin.<name>]` settings differ or it was
  disabled; theme, font, order or other panels' changes keep it (and its history).
- ping: no setuid, no spawning `ping`, no raw sockets; `getaddrinfo` only on the worker,
  once per name and again every 10 minutes or after a failure.
- Out of scope: images, `TEXT` rows / `set_text` (slice 4), the freeze (slice 5).

## Review Focus

1. A ping host that never answers, or a name that does not resolve → its row shows "--",
   the other hosts keep their values, the window never stalls — Task 5 (`pingUnreachable`).
2. `ping_group_range` excluding the user → one log line naming the sysctl, rows "--", no
   warning flood every round — Task 5 (`pingNotPermittedHint` on the pure helper).
3. Quitting (or Apply with new ping hosts) while a slow `sample()` hangs → returns within
   ~2 s with one warning; the stuck thread later returning does not crash — Task 2
   (`abandonedSampleIsLeakedSafely`).
4. Apply that only changes the theme with ping enabled → no new ping instance, no wait,
   history continues — Task 3 (`applyKeepsUnchangedPluginInstance`).
5. A plugin pushing from a thread of its own while its slow `sample()` runs → ignored with
   one warning, no data race — Task 2 (`slowForeignThreadIgnored`).

---

### Task 1: ABI v0.4 — `QK_PLUGIN_SLOW`

**Files:** `include/qkrellm/plugin.h`, `src/pluginhost/pluginloader.cpp` (flag check),
`tests/abi/abi_c11.c`, `tests/unit/plugins/{CMakeLists.txt,testplugin.c}`,
`tests/unit/tst_pluginhost.cpp`, `CHANGELOG.md`, `docs/plugin-api.md` (threading section).

**Interfaces — Produces:**
```c
#define QK_ABI_VERSION_MINOR 4u
/* qk_plugin_descriptor.flags */
#define QK_PLUGIN_SLOW 0x1u /* sample() may block: the host calls it on the plugin's own thread */
```
- New test plugin variant `slow` (VARIANT 16): flag `QK_PLUGIN_SLOW`, options
  `delayMs` (INT 0–60000, default 0) and `foreignPush` (BOOL, default false); `create` records
  `pthread_self()`; `sample` sleeps `delayMs`, pushes row 0 (`key "value"`) = round
  counter, row 1 (`key "thread"`) = 1 when `pthread_self()` differs from create's thread,
  and with `foreignPush` starts and joins a thread that pushes to row 0 (must be ignored).
  The existing `flags` variant now sets bit `0x2` (still refused).

- [ ] **Step 1:** Tests: `rejectsInvalidPlugins_data` keeps `flags` (bit 0x2 refused);
  `loadsSlowFlag`: `loader.load("slow")` non-null and `descriptor->flags == QK_PLUGIN_SLOW`;
  `abi_c11.c` pins `QK_PLUGIN_SLOW == 1u` and `QK_ABI_VERSION_MINOR == 4u`.
- [ ] **Step 2:** Run `ctest --preset dev -R 'pluginhost|abi'`: FAIL (no `QK_PLUGIN_SLOW`).
- [ ] **Step 3:** Add the macro and the bump; loader refuses `flags & ~QK_PLUGIN_SLOW`;
  descriptor comment for `flags` names the flag and the threading contract (one paragraph,
  in `plugin.h` and `docs/plugin-api.md`); CHANGELOG "Plugin ABI 0.4".
- [ ] **Step 4:** Same ctest: PASS; 32-bit pins via `/tmp/qkrellm/scratch/abi32/probe.c`
  on i686/armv7a/x86_64/aarch64 (unchanged layout).
- [ ] **Step 5:** Commit `feat(abi)!: plugin ABI v0.4 — QK_PLUGIN_SLOW`.

### Task 2: Slow plugins on their own thread

**Files:** `src/pluginhost/pluginmonitor.{h,cpp}`, new `src/pluginhost/plugincontext.h`
(plain struct, header only), `src/pluginhost/CMakeLists.txt` (`Threads::Threads`),
`tests/unit/tst_pluginhost.cpp`.

**Interfaces — Produces:**
```cpp
struct PluginMonitor::Limits {
    std::chrono::milliseconds stopWait{2000};    ///< destroy waits this long for sample()
    std::chrono::milliseconds longSample{30000}; ///< then one "still running" warning
};
static std::unique_ptr<PluginMonitor> create(std::shared_ptr<const PluginLoader::Loaded>,
    core::MetricRegistry&, std::chrono::milliseconds tick,
    const core::PluginSettings& settings = {}, Limits limits = {});
[[nodiscard]] bool slow() const;
[[nodiscard]] bool sampling() const; ///< a slow sample() is running (tests)
int periodTicks() const override;    ///< slow: 1 (the monitor counts its own period)
/// Tests: blocks until the running slow sample() returns or `timeout` passes; true if idle.
bool waitIdle(std::chrono::milliseconds timeout);
```
`PluginContext` (owned through `std::shared_ptr`, `host_ctx` points to it): plugin name and
dir copies, `qk_host_api`, rows (`key`, `label`, format, chart fields), preallocated
`std::vector<float> staged` and `std::vector<std::uint8_t> pushed`, `std::atomic<Phase>`,
`std::atomic<std::thread::id> sampler` (thread allowed during Sample),
`std::atomic<bool>` misuse flags, `std::shared_ptr<const PluginLoader::Loaded>` (keeps the
library), worker state (`std::mutex`, `std::condition_variable`, `running`, `stop`,
`resultReady`, `status`, start time). Host callbacks use only the context.

- [ ] **Step 1: Tests (tst_pluginhost, `Limits{.stopWait = 100ms, .longSample = 200ms}`
  where timing matters):**
  - `slowSampleRunsOnItsOwnThread`: tick, `waitIdle(5s)`, tick → `thread` row history
    `[1]`, `value` row `[1]`.
  - `slowValuesPublishedAtNextTick`: after the first tick and `waitIdle`, history sizes are 0;
    after the second tick, 1.
  - `slowSkippedRoundIsNaN`: `delayMs=300`; tick, tick (still running) → `[NaN]`;
    `waitIdle`, tick → `[NaN, 1]`.
  - `slowLongSampleWarnsOnce`: `delayMs=600`, `longSample=200ms`: ticks every 100 ms until
    idle → exactly one warning `"plugin 'slow': sample() still running after"`.
  - `abandonedSampleIsLeakedSafely`: `delayMs=1500`, `stopWait=100ms`; tick, destroy the
    monitor → returns in < 1 s with one warning `"abandoned"`; sleep 2 s (the thread
    returns and pushes into the leaked context) → no crash (ASan clean).
  - `slowForeignThreadIgnored`: `foreignPush=true` → one warning "push() ignored", `value`
    row holds the round counter.
  - `sampleDoesNotAllocate` (normal) unchanged; new `slowTickDoesNotAllocate`: after warm-up,
    the allocation probe around 20 `tick()`s with `delayMs=0` reads 0.
- [ ] **Step 2:** Run `ctest --preset dev -R pluginhost`: FAIL (no `Limits`/`waitIdle`).
- [ ] **Step 3:** Move host-facing state into `PluginContext`; `hostPush` writes `staged`
  and `pushed`; normal `sample()` = call + publish (same results as today). Slow: the worker
  starts after a successful `create()` (a `std::system_error` from `std::thread` = create
  failure, instance destroyed) and waits on the condition variable; `sample()` on the main
  thread does, in order: publish a ready result; warn once if running longer than
  `longSample`; when due, start the next sample or push NaN for the skipped round.
  Destructor: set `stop`, wait up to `stopWait`; idle → join, `destroy()`; still running →
  detach, push the context's `shared_ptr` into a function-static
  `std::vector<std::shared_ptr<PluginContext>>` (guarded by a mutex), warning
  `"qkrellm: plugin '%s': sample() did not return in %lld ms; abandoned (not destroyed)"`.
- [ ] **Step 4:** `ctest --preset dev -R pluginhost` and `ctest --preset asan -R pluginhost`:
  PASS. Then once under ThreadSanitizer (local only, not a preset): configure
  `/tmp/qkrellm/build/tsan` from `dev-clang` with `-DCMAKE_CXX_FLAGS=-fsanitize=thread
  -DCMAKE_C_FLAGS=-fsanitize=thread -DCMAKE_EXE_LINKER_FLAGS=-fsanitize=thread
  -DCMAKE_MODULE_LINKER_FLAGS=-fsanitize=thread`, run `tst_pluginhost`: no report in our
  code (reports only inside uninstrumented Qt are noted, not fixed).
- [ ] **Step 5:** Commit `feat(pluginhost): slow plugins sample on their own thread`.

### Task 3: Plugin instances kept across Apply

**Files:** new `src/pluginhost/plugininstances.{h,cpp}`, `src/core/sampler.{h,cpp}`,
`src/app/layout.{h,cpp}`, `src/app/session.{h,cpp}`, `tests/unit/tst_layout.cpp`,
`tests/unit/tst_session.cpp`.

**Interfaces — Consumes:** `PluginMonitor::create` (Task 2). **Produces:**
```cpp
// core::Sampler
void addMonitor(std::shared_ptr<Monitor> monitor); // unique_ptr callers still compile
// pluginhost
class PluginInstances {
public:
    PluginInstances() = default;
    [[nodiscard]] PluginLoader& loader();
    void beginBuild();  ///< forgets load failures; marks every instance unused
    /// The kept instance when `settings` equal the ones it was created with; otherwise the
    /// old one is destroyed first, then a new one created. nullptr on failure (not kept).
    [[nodiscard]] std::shared_ptr<PluginMonitor> acquire(const std::string& name,
        const core::PluginSettings& settings, core::MetricRegistry& registry,
        std::chrono::milliseconds tick);
    void endBuild();    ///< destroys instances not acquired since beginBuild()
    [[nodiscard]] std::size_t creations() const; ///< tests
    [[nodiscard]] std::size_t size() const;      ///< live instances (tests)
};
// app
LayoutResult buildLayout(const core::Config&, core::MetricRegistry&, core::Sampler&,
                         ui::MainWindow&, pluginhost::PluginInstances* plugins = nullptr);
```
`buildLayout` calls `beginBuild()`/`endBuild()` only when `plugins` is non-null (so a
config with no plugin enabled destroys any previous instance but still looks nothing up).
`AppSession` replaces `PluginLoader m_plugins` with `PluginInstances m_plugins`, declared
after `m_registry` and before `m_sampler`; `apply()` drops its `forgetFailures()` call
(now in `beginBuild`).

- [ ] **Step 1: Tests:**
  - tst_session `applyKeepsUnchangedPluginInstance`: example plugin `hello` enabled; apply
    the same config with another theme → `creations()` unchanged, `hello` history grows
    from where it was (no reset to step 1); apply with `[plugin.hello] step=2` →
    `creations()` + 1; apply with plugins empty → `size() == 0`.
  - tst_session `applyReorderKeepsInstance`: `plugin.hello` moved after another kind →
    `creations()` unchanged, panel position changed.
  - tst_layout: existing plugin tests switch to `PluginInstances`; `defaultConfigLoadsNoPlugin`
    asserts `instances.loader().lookups() == 0`.
  - tst_sampling: existing tests unchanged (shared ownership).
- [ ] **Step 2:** Run `ctest --preset dev -R 'session|layout|sampling'`: FAIL (compile).
- [ ] **Step 3:** Implement as in the interfaces; a recreated instance keeps its metric ids
  (registry persists), so history continues when its rows are the same.
- [ ] **Step 4:** Full `ctest --preset dev` and `--preset asan`: PASS.
- [ ] **Step 5:** Commit `feat(app): plugin instances survive Apply unless their options change`.

### Task 4: ping core helpers (pure C)

**Files:** new `plugins/ping/{pingcore.h,pingcore.c,CMakeLists.txt}`,
`plugins/CMakeLists.txt`, new `tests/unit/tst_pingcore.cpp`, `tests/unit/CMakeLists.txt`.

**Interfaces — Produces** (`pingcore.h`, C11, `extern "C"` guarded, no host types):
```c
#define PING_MAX_HOSTS 16
/* Row key from a host name: lowercase, [^a-z0-9] -> '-', at most 31 chars; "" -> "host".
   Returns the length written (out has `size` bytes, NUL-terminated). */
size_t ping_row_key(const char* name, char* out, size_t size);
/* ICMP (AF_INET, type 8) or ICMPv6 (AF_INET6, type 128) echo request, id 0 and checksum 0
   (the kernel fills both on ping sockets), `seq`, 8-byte payload. Returns its length, 0 if
   `size` is too small. */
size_t ping_build_echo(uint8_t* buf, size_t size, int family, uint16_t seq);
/* 1 and *seq when `buf` is an echo reply (type 0 / 129) of at least 8 bytes, else 0. */
int ping_parse_reply(const uint8_t* buf, size_t len, int family, uint16_t* seq);
/* Milliseconds from `start` to `end` (CLOCK_MONOTONIC). */
double ping_elapsed_ms(struct timespec start, struct timespec end);
/* Text for a socket() errno: EACCES/EPERM -> the ping_group_range explanation
   ("unprivileged ICMP not allowed: set net.ipv4.ping_group_range to include your group"),
   others -> strerror-like "socket(): <reason>". Static strings. */
const char* ping_socket_hint(int err);
```
A static library `qkrellm_ping_core` (C, `AUTOMOC OFF`) used by the plugin and by
`tst_pingcore` only.

- [ ] **Step 1: Tests (`tst_pingcore`):** `rowKeys` — `"1.1.1.1"`→`"1-1-1-1"`,
  `"Router.LAN"`→`"router-lan"`, `"::1"`→`"--1"`, `""`→`"host"`, a 40-char name → 31
  chars; `echoRequest` — v4 buffer starts `08 00 00 00 00 00` then seq big-endian, v6
  starts `80`, size 16, too small → 0; `parseReply` — type 0 / 129 with seq 0x1234 → 1 and
  0x1234, a request or 7 bytes → 0; `elapsed` — 1 s 500 µs apart → 1000.5;
  `pingNotPermittedHint` — `EACCES` and `EPERM` mention `ping_group_range`.
- [ ] **Step 2:** Run `ctest --preset dev -R pingcore`: FAIL (missing).
- [ ] **Step 3:** Implement `pingcore.c` (`_POSIX_C_SOURCE=200809L`, `<netinet/ip_icmp.h>`
  and `<netinet/icmp6.h>` constants).
- [ ] **Step 4:** Same ctest: PASS.
- [ ] **Step 5:** Commit `feat(ping): ICMP echo helpers`.

### Task 5: ping plugin

**Files:** new `plugins/ping/ping.c`, `plugins/ping/CMakeLists.txt` (module `ping.so`,
installed like cpufreq), `tests/unit/tst_pluginhost.cpp`, `docs/plugin-api.md` (bundled
plugins), `docs/configuration.md` (`[plugin.ping]`), `docs/roadmap.md`,
`docs/resource-budget.md`, `CHANGELOG.md`.

**Interfaces — Consumes:** Task 1 flag, Task 4 helpers, slice-2 `qk::` C accessors.
Descriptor: name "Ping", description "Round-trip time to hosts (ICMP echo)", `period_ms`
5000, flags `QK_PLUGIN_SLOW`. Options: `hosts` (STRING_LIST, default `""`), `timeout`
(INT ms, 100–10000, default 1000).

Behaviour:
- `create`: reads `hosts` (at most `PING_MAX_HOSTS`, more → one log line); no host →
  log "set the hosts to ping (option hosts)" and `QK_ERROR`. One row per host:
  `MILLISECONDS`, `QK_ROW_CHART`, label = item label or name, key `ping_row_key(name)` with
  `-2`, `-3`… for repeats. No I/O in `create` (no resolving, no socket).
- `sample` (worker): resolve names due (first round, every 600 s, or failed last round)
  with `getaddrinfo(AF_UNSPEC, SOCK_DGRAM)`, first result; open the `SOCK_DGRAM` ICMP
  socket of a family the first time a host needs it (non-blocking, `CLOEXEC`); send one echo per resolved host
  (seq = `(round & 0x0fff) << 4 | index`), `poll` both sockets until every reply or
  `timeout`, match replies by seq, push `ping_elapsed_ms`; no reply → not pushed. A socket
  that cannot be opened → `ping_socket_hint(errno)` logged once (again only after a later
  success), rows not pushed, `QK_OK`.
- `destroy`: closes sockets, frees hosts.

- [ ] **Step 1: Tests (tst_pluginhost):**
  - `pingNeedsHosts`: no `hosts` → create fails (expected warnings).
  - `pingRowsFromHosts`: `hosts=127.0.0.1=local, 127.0.0.1, ::1` → rows keys
    `127-0-0-1`, `127-0-0-1-2`, `--1`; labels `local`, `127.0.0.1`, `::1`; format
    MILLISECONDS; `monitor->slow()`.
  - `pingLoopback`: QSKIP unless `/proc/sys/net/ipv4/ping_group_range` includes `getgid()`;
    `hosts=127.0.0.1`, tick, `waitIdle(5s)`, tick → value finite, ≥ 0, < 1000.
  - `pingUnreachable`: `hosts=127.0.0.1, 192.0.2.1` (TEST-NET-1, never answers),
    `timeout=200` (with the same QSKIP) → first row finite, second NaN; the round returns
    in < 1 s.
- [ ] **Step 2:** Run `ctest --preset dev -R pluginhost`: FAIL (no ping.so).
- [ ] **Step 3:** Implement `ping.c` against the public headers only.
- [ ] **Step 4:** `ctest --preset dev`, `--preset asan`, `--preset release`: PASS; budget:
  `benchmarks/measure.sh` default A/B against `main` (unchanged) and once with
  `enabled=ping`, `hosts=127.0.0.1` — record the cost in `docs/resource-budget.md`.
  Screenshot (Xvfb `:97`) of a panel with ping rows; kill the instance afterwards.
- [ ] **Step 5:** Docs (spec unchanged unless the build differs); roadmap: slice 3 checked,
  "Next steps" → slice 4. Commit `feat(plugins): ping — round-trip time with unprivileged ICMP`.

### Task 6: Lint, review, hand-off

- [ ] `scripts/lint.sh` clean (multi-line init lists for the CI's older clang-tidy).
- [ ] Fresh final reviewer (opus) over `main..HEAD` plus `abi-guardian` (ABI and
  `src/pluginhost/` changed) and `perf-reviewer` (threads, sampler ownership); fix
  critical/important findings, record minors in the roadmap.
- [ ] Report to the maintainer (Portuguese) and wait for "pode passar para a main".
