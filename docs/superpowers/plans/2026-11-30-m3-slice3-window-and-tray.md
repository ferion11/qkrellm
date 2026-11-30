# M3 slice 3 — Window options, window menu and tray icon Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `qkrellm.conf` can turn off the window decorations (the window is then moved by
dragging it), keep qkrellm out of the taskbar and above other windows, and enable a tray
icon; the window remembers its position; a right-click menu (and the tray menu) offers Quit.

**Architecture:** A `[Window]` section in the configuration (core). The app applies it as Qt
window flags before showing the window, restores/saves the position in a separate state file,
and builds one `QMenu` used both as the window's context menu and the tray menu. `MainWindow`
starts a system move on a left-button press.

**Tech Stack:** C++20, Qt 6 Widgets (`QSystemTrayIcon`, `QMenu`, `QWindow::startSystemMove`),
Qt Test, CMake presets (outputs under `/tmp/qkrellm`).

**Spec:** `docs/superpowers/specs/2026-11-30-m3-config-and-themes-design.md` (sections 6.4,
6.5; section 8 step 3).

## Global Constraints

- Qt ≥ 6.5; link only Qt Core/Gui/Widgets (`budget.qt_modules`); no new libraries (no direct
  xcb or D-Bus use).
- Defaults keep today's window exactly: decorations on, in the taskbar, not on top, no tray.
- The tray icon is **off by default and outside the resource budget** (maintainer's decision):
  the budget is checked with the default configuration; the tray's cost is measured and
  recorded only.
- `qkrellm.conf` is still never written by the app (no Apply yet). The window position is
  runtime state, saved in `$XDG_STATE_HOME/qkrellm/state.ini` (default
  `~/.local/state/qkrellm/state.ini`) — spec 6.1 listed it under `[Window]`; this plan moves
  it so the "no write until Apply" rule holds (update the spec).
- Wayland: no position save/restore (the compositor owns placement); flags are applied and
  may be ignored (ADR 0008).
- No allocation per tick; nothing here runs per tick.
- Builds/tests only under `/tmp/qkrellm`; English code and docs.

## Review Focus

1. A saved position that is off every current screen (monitor unplugged, resolution
   changed) → ignored, the window manager places it — Task 2 test.
2. No system tray available (no StatusNotifier host, offscreen) with `trayIcon=true` → no
   icon, no crash, the window menu still has Quit — Task 3 test.
3. `decorations=false` and `trayIcon=false` together → Quit is still reachable (window
   menu) — Task 2 test.
4. The state file's directory does not exist / is not writable → created / warning, never a
   crash at quit — Task 2 test.
5. `[Window]` values hand-edited wrongly (`alwaysOnTop=maybe`) → default + warning — Task 1
   test.

---

### Task 1: `[Window]` configuration

**Files:** Modify `src/core/config.h`, `src/core/config.cpp`; test `tests/unit/tst_config.cpp`.

**Interfaces:**
- Produces (`core/config.h`):
  ```cpp
  struct WindowConfig {
      bool decorations = true;
      bool skipTaskbar = false;
      bool alwaysOnTop = false;
      bool trayIcon = false;
  };
  // in struct Config:
  WindowConfig window{};
  ```
- File keys `[Window] decorations, skipTaskbar, alwaysOnTop, trayIcon` (booleans as
  elsewhere); `saveConfig` writes all four.

- [ ] **Step 1: Failing tests** in `tst_config.cpp`: `windowRoundTrip` (all four flipped,
  save, load → equal, no warnings); `windowDefaults` (absent section → the defaults above);
  `badWindowValue` (`alwaysOnTop=maybe` → false + 1 warning). Extend `sameConfig` with the
  window fields.
- [ ] **Step 2: Run** `cmake --build --preset dev 2>&1 | grep -m3 error` → missing
  `WindowConfig`.
- [ ] **Step 3: Implement** (reuse `parseBool`; the section name is `Window`).
- [ ] **Step 4: Run** `ctest --preset dev --output-on-failure` → `100% tests passed`.
- [ ] **Step 5: Commit** `feat(core): [Window] configuration`

### Task 2: Window flags, drag to move, window menu, remembered position

**Files:**
- Create: `src/app/windowsetup.h`, `src/app/windowsetup.cpp` (in `qkrellm_app`)
- Modify: `src/ui/mainwindow.h/.cpp` (drag), `src/app/main.cpp`, `src/app/CMakeLists.txt`
- Test: `tests/unit/tst_window.cpp` (new, `LIBS qkrellm_app`)

**Interfaces:**
- Consumes: Task 1 `WindowConfig`.
- Produces (namespace `qk::app`, `app/windowsetup.h`):
  ```cpp
  /// Qt window flags for `config` on top of `base` (Frameless, Tool, StaysOnTop).
  [[nodiscard]] Qt::WindowFlags windowFlagsFor(const core::WindowConfig& config,
                                                Qt::WindowFlags base);
  /// $XDG_STATE_HOME/qkrellm/state.ini (falls back to ~/.local/state).
  [[nodiscard]] QString defaultStatePath();
  /// Saved top-left position, if any and still on a screen (`onScreen` injectable for tests;
  /// default: QGuiApplication::screenAt(p) != nullptr).
  [[nodiscard]] std::optional<QPoint> loadWindowPosition(
      const QString& statePath, const std::function<bool(QPoint)>& onScreen = {});
  /// Writes [Window] position=x,y (creating the directory); false + qWarning on failure.
  bool saveWindowPosition(const QString& statePath, QPoint position);
  /// The menu shared by the window (right click) and the tray: "Quit" in this slice
  /// ("Preferences…" comes with slice 4). Owned by `parent`.
  [[nodiscard]] QMenu* createAppMenu(QWidget* parent);
  ```
- `MainWindow`: a left-button press anywhere on it (panels pass unhandled presses up) calls
  `windowHandle()->startSystemMove()`; `setContextMenuPolicy(Qt::ActionsContextMenu)` is set
  by the app with the menu's actions added to the window.
- `main.cpp`: apply `windowFlagsFor(config.window, window.windowFlags())` before `show()`;
  unless the platform is `wayland`, restore the position before `show()` and save it on
  `QCoreApplication::aboutToQuit`.

- [ ] **Step 1: Failing tests** in `tst_window.cpp` (offscreen):
  - `flagsFromConfig`: defaults → none of Frameless/Tool/StaysOnTop added;
    each option adds exactly its flag (`decorations=false` → `FramelessWindowHint`,
    `skipTaskbar` → `Qt::Tool`, `alwaysOnTop` → `WindowStaysOnTopHint`).
  - `positionRoundTrip`: save (120, 340) to a `QTemporaryDir` path whose subdirectory does
    not exist → true; load with `onScreen` always true → (120, 340).
  - `positionOffScreenIgnored`: same file, `onScreen` false → `nullopt`.
  - `positionMissingOrGarbage`: absent file → nullopt; `position=abc` → nullopt.
  - `saveFailsGracefully`: path under a regular file (`<file>/x/state.ini`) → false, no crash.
  - `quitAlwaysReachable`: `createAppMenu` has an action whose text contains "Quit" and that
    triggers `QCoreApplication::quit` (check with a `QSignalSpy` on `aboutToQuit` after
    `trigger()` and one `processEvents`).
- [ ] **Step 2: Run** — compile errors for the new header.
- [ ] **Step 3: Implement**, add `windowsetup.*` to `qkrellm_app`, wire `main.cpp`.
- [ ] **Step 4: Run** `ctest --preset dev --output-on-failure` → `100% tests passed`. Manual,
  on the maintainer's X11 session: `decorations=false` window moves by dragging; right click →
  Quit works; position restored after restart; `skipTaskbar` hides it from the taskbar (note
  the window manager in the commit message; if `Qt::Tool` misbehaves there, ledger it and
  report — do not add libraries).
- [ ] **Step 5: Commit** `feat(app): window options, drag to move, window menu, remembered position`

### Task 3: Tray icon

**Files:**
- Create: `src/app/resources/qkrellm-64.png` (rendered once from
  `packaging/io.github.ferion11.qkrellm.svg` with ImageMagick, committed; no build-time SVG)
- Modify: `src/app/windowsetup.h/.cpp`, `src/app/CMakeLists.txt` (`qt_add_resources` prefix
  `/qkrellm/icons`), `src/app/main.cpp`
- Test: `tests/unit/tst_window.cpp`

**Interfaces:**
- Consumes: Task 2 `createAppMenu`; Task 1 `trayIcon`.
- Produces:
  ```cpp
  /// A tray icon with `menu`, or nullptr when there is no system tray. A left click
  /// (QSystemTrayIcon::Trigger) shows or hides `window`. Owned by `window`.
  QSystemTrayIcon* createTrayIcon(QWidget& window, QMenu* menu);
  ```
  `main.cpp` creates it only when `config.window.trayIcon`; the app icon (`:/qkrellm/icons/
  qkrellm-64.png`) is also set as the window icon.
- [ ] **Step 1: Failing tests**: `trayAbsentIsHarmless` — offscreen has no tray:
  `createTrayIcon` returns nullptr; `appIconLoads` — `QIcon(":/qkrellm/icons/qkrellm-64.png")`
  is not null.
- [ ] **Step 2: Run** — compile error.
- [ ] **Step 3: Implement**; render the PNG
  (`magick -background none -density 384 packaging/io.github.ferion11.qkrellm.svg -resize 64x64 src/app/resources/qkrellm-64.png`,
  output under the repo is intended here: it is a committed asset, not a build output).
- [ ] **Step 4: Run** `ctest --preset dev --output-on-failure` → pass. Manual in the
  maintainer's session: icon visible, left click toggles the window, menu Quit works.
  Measure with `trayIcon=true` (xcb, `measure.sh --runs 5 --seconds 40 --config <file>`) vs
  the default, record both.
- [ ] **Step 5: Commit** `feat(app): optional tray icon`

### Task 4: Docs, ADR, budget

**Files:** `docs/configuration.md` (Window section; also fix the run-on line after the
labels paragraph), `docs/adr/0014-tray-icon-outside-budget.md` (via the `adr` skill: optional
tray icon, off by default, outside the budget, measured cost), `docs/adr/README.md` index,
`docs/resource-budget.md` (default xcb `--check --runs 5 --seconds 40`; tray-on numbers),
spec 6.1/6.4 (position in `state.ini`), `docs/roadmap.md`, `CHANGELOG.md`.

- [ ] **Step 1:** write the docs and ADR.
- [ ] **Step 2:** `ctest --preset dev|asan|release`, `scripts/lint.sh` → OK; default budget
  `budget: OK`.
- [ ] **Step 3: Commit** `docs: window options, tray icon ADR 0014, budget`
