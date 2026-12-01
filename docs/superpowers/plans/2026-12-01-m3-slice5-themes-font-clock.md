# M3 slice 5 — Themes, font option and clock formats Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The user can pick a theme (colours and sizes, built-in or their own `theme.ini`),
switch the panel text to a system font, and set the clock's date and time formats — in
`qkrellm.conf` and in Preferences, applied without restarting.

**Architecture:** A theme is a `theme.ini` read into the existing `ui::Theme` struct (ui);
built-ins are Qt resources, user themes live under `$XDG_DATA_HOME/qkrellm/themes/<name>/`.
`MainWindow` gains `setTheme` / `setTextRenderer`, used by `AppSession::apply` before the
panels are rebuilt. The clock formats are parsed once into tokens (core, QtCore only) and
formatted into the existing `TextBuffer` without allocating.

**Tech Stack:** C++20, Qt 6 (Core `QSettings`/`QLocale`, Gui `QColor`/`QFont`, Widgets),
Qt Test, CMake presets (outputs under `/tmp/qkrellm`).

**Spec:** `docs/superpowers/specs/2026-11-30-m3-config-and-themes-design.md` (6.9, 6.10;
section 8 step 5). ADR 0007 (formats), ADR 0011 (bitmap text by default).

## Global Constraints

- Qt ≥ 6.5; Qt Core/Gui/Widgets only; no images in themes (no SVG, no PNG): a new ADR
  supersedes the image part of ADR 0007.
- Defaults reproduce today's window exactly: built-in theme `dark` = today's `Theme`
  values, `font=bitmap`, `dateFormat=MM-dd`, `timeFormat=HH:mm`.
- The default path must not construct a `QFont` nor populate the font database
  (`tst_bitmaptext`); `font=system` pays that cost by the user's choice (measured and
  documented). Startup ≤ 150 ms and idle ≤ 2 ‰ with the defaults.
- The clock row stays allocation-free per tick (allocation tests in `tst_layout`/`tst_panels`
  cover a config with custom formats).
- `configVersion` stays 2: the new keys are additive, with defaults.
- Invalid values (unknown theme, bad colour, size out of range, empty format) → default and
  one warning; never fail startup.
- Builds/tests only under `/tmp/qkrellm`; English code, UI text and docs.

## Review Focus

1. A user `theme.ini` with only some keys, a malformed colour (`#12345`, `blue-ish`) or a
   size out of range → the missing/bad ones take the `dark` values, one warning each — Task 2.
2. `theme=` naming a theme that does not exist (deleted user theme) → `dark` + warning, and
   Preferences still opens and shows the list — Tasks 2 and 4.
3. A clock format with unknown letters, quotes, or long literal text → rendered as literal,
   never longer than the panel's `TextBuffer` (truncated), never allocating — Task 1.
4. `font=system` with a family that is not installed → Qt's fallback font, no crash; switching
   back to `bitmap` at runtime → panels use the atlases again — Task 3.
5. Apply of a theme with another `panelWidth`/`chartHeight` → the window resizes to the new
   width and charts use the new default height — Task 4.

---

### Task 1: Clock formats (core) and the clock row

**Files:** Create `src/core/clockformat.h/.cpp`; modify `src/core/config.h/.cpp`
(`dateFormat`, `timeFormat` in `[General]`), `src/app/layout.cpp` (`addClock`); tests
`tests/unit/tst_clockformat.cpp`, `tst_config.cpp`, `tst_layout.cpp`.

**Interfaces:**
```cpp
namespace qk::core {
/// A QDateTime-like pattern parsed once: d dd ddd dddd M MM MMM MMMM yy yyyy h hh H HH
/// m mm s ss AP ap, 'quoted text' ('' = a quote); anything else literal. Month/day
/// names come from QLocale::system() at parse time (setup only).
class ClockFormat {
public:
    explicit ClockFormat(const QString& pattern);   // allocates (setup)
    /// Writes the formatted time into `out` (at most out.size() UTF-16 units, truncated);
    /// returns the length. No allocation.
    std::size_t format(const std::tm& time, std::span<char16_t> out) const;
};
}
```
Config: `std::string Config::dateFormat = "MM-dd"`, `std::string Config::timeFormat =
"HH:mm"` (empty string → default + warning).
`addClock`: two `ClockFormat`s owned by the builder's panel lambdas (captured by
`std::shared_ptr`, created at setup); label = date, value = time.

- [ ] **Step 1: Failing tests** — `tst_clockformat`: defaults on 2026-12-01 07:38:05 →
  "12-01" and "07:38"; `"yyyy-MM-dd"` → "2026-12-01"; `"d/M/yy"` → "1/12/26";
  `"h:mm AP"` at 19:05 → "7:05 PM"; `"'at' HH'h'"` → "at 07h"; `"''"` → "'"; unknown letters
  `"Q x"` literal; a 200-char pattern into a 32-unit buffer → 32 units, no overflow;
  `AllocProbe` around 1000 `format()` calls → 0 (enable `ENABLE_EXPORTS`).
  `tst_config`: `dateFormat`/`timeFormat` round-trip and defaults; empty → default + warning.
  `tst_layout::configBuiltLayoutDoesNotAllocate` gains `dateFormat="ddd d MMM"`.
- [ ] **Step 2: Run** → compile errors.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest --preset dev --output-on-failure` → pass; default window
  unchanged (screenshot as before).
- [ ] **Step 5: Commit** `feat(clock): configurable date and time formats`

### Task 2: Themes (ui) and ADR

**Files:** Create `src/ui/themeloader.h/.cpp`, `src/ui/themes/dark.ini`,
`src/ui/themes/light.ini` (resources `:/qkrellm/themes/<name>.ini`),
`docs/adr/0016-themes-are-colours-and-sizes.md` (supersedes the image part of 0007; index in
`docs/adr/README.md`); modify `src/ui/CMakeLists.txt`, `src/core/config.h/.cpp`
(`std::string Config::theme = "dark"`); test `tests/unit/tst_theme.cpp`.

**Interfaces:**
```cpp
namespace qk::ui {
struct ThemeLoad { Theme theme; std::vector<std::string> warnings; };
/// Reads a theme.ini: [Colors] windowBackground chartBackground chartGrid text dimText
/// seriesPrimary seriesSecondary seriesMuted (#rrggbb or #aarrggbb); [Sizes] panelWidth
/// (40-400) chartHeight (4-200) panelPadding (0-10). Missing/bad keys keep `base`'s.
ThemeLoad loadTheme(const QString& path, const Theme& base = Theme{});
/// "dark", "light", then user theme directory names (sorted), without duplicates.
std::vector<std::string> themeNames();
/// Built-in resource path or $XDG_DATA_HOME/qkrellm/themes/<name>/theme.ini; empty if none.
QString themePath(const std::string& name);
/// themePath + loadTheme; unknown name → dark + a warning.
ThemeLoad themeNamed(const std::string& name);
}
```
`dark.ini` holds exactly today's `Theme` defaults; `light.ini`: windowBackground #e9ecef,
chartBackground #ffffff, chartGrid #ced4da, text #212529, dimText #6c757d, seriesPrimary
#1c7ed6, seriesSecondary #e8590c, seriesMuted #a5d8ff; same sizes.

- [ ] **Step 1: Failing tests** — `darkEqualsDefaults` (every field of `themeNamed("dark")`
  equals `Theme{}`); `lightLoads` (no warnings, `text` = #212529); `partialAndBadKeys`
  (temp file with `text=#ff0000`, `dimText=#12345`, `panelWidth=9999` → text red, dimText
  and panelWidth from base, 2 warnings); `unknownName` (→ dark + 1 warning); `userThemes`
  (`XDG_DATA_HOME` = temp dir with `themes/mine/theme.ini` → `themeNames()` ends with
  "mine", `themePath("mine")` points there); `tst_config`: `theme` round-trip, default
  "dark".
- [ ] **Step 2–4:** run (fail), implement, run (pass).
- [ ] **Step 5: Commit** `feat(ui): colour-and-size themes, dark and light built in (ADR 0016)`

### Task 3: Font option

**Files:** `src/core/config.h/.cpp` (`font` bitmap|system, `fontFamily` (empty = the
application font), `fontSize` px 6–32, default 9); `src/ui/mainwindow.h/.cpp`; test
`tests/unit/tst_panels.cpp`, `tst_config.cpp`.

**Interfaces:**
- `std::unique_ptr<TextRenderer> ui::makeTextRenderer(const core::Config& config, qreal dpr);`
  — bitmap atlas (default; as today, with today's fallback), or `SystemFontTextRenderer` with
  `QFont(family)` at `fontSize` px.
- `void MainWindow::setTextRenderer(std::unique_ptr<TextRenderer>)` and
  `void MainWindow::setTheme(const Theme&)` — only between `clearPanels()` and rebuilding
  (panels reference both).
- `MainWindow(const MetricRegistry&, Theme theme = {}, std::unique_ptr<TextRenderer> text = {},
  QWidget* parent = nullptr)` — null `text` = bitmap.
- [ ] **Step 1: Failing tests** — `tst_config`: `font`, `fontFamily`, `fontSize` round-trip;
  `font=comic` → bitmap + warning; `fontSize=99` → 9 + warning. `tst_panels`:
  `systemFontRenderer` (config `font=system, fontSize=12` → renderer `lineHeight()` ≥ 12 and
  not a `BitmapTextRenderer`); `bitmapByDefault` (default config → `BitmapTextRenderer`);
  `tst_bitmaptext` keeps passing (default path: no font database).
- [ ] **Step 2–4:** run (fail), implement, run (pass).
- [ ] **Step 5: Commit** `feat(ui): system font option for the panels`

### Task 4: Apply and Preferences

**Files:** `src/app/session.cpp` (`AppSession` builds the window with the configured theme
and renderer; `apply` sets them before rebuilding panels, then `adjustSize()`),
`src/ui/preferencesdialog.h/.cpp` (General page: `theme` QComboBox of `themeNames()`,
`font` QComboBox Bitmap/System, `fontFamily` QFontComboBox enabled only for System,
`fontSize` QSpinBox, `dateFormat`/`timeFormat` QLineEdit with a live preview label
`clockPreview`); tests `tst_session.cpp`, `tst_preferences.cpp`.

- [ ] **Step 1: Failing tests** — `tst_session::applyThemeResizes` (apply a temp user theme
  with `panelWidth=120` via `XDG_DATA_HOME` → `window().sizeHint().width()` ≥ 120, a chart's
  `sizeHint().height()` = the theme's `chartHeight`); `applyFontRoundTrip` (system → bitmap →
  the renderer is a `BitmapTextRenderer` again); `tst_preferences::themeFontClock` (pick
  "light", System 12, `dateFormat` "yyyy-MM-dd" → `config()` has them; an unknown configured
  theme name stays selectable as "<name> (missing)" and round-trips unchanged; the preview
  shows today's date in the format).
- [ ] **Step 2–4:** run (fail), implement, run (pass).
- [ ] **Step 5: Commit** `feat(app,ui): theme, font and clock formats in Preferences`

### Task 5: Docs and budget

**Files:** `docs/configuration.md` (keys), `docs/themes.md` (format, built-ins, user themes,
an example), `docs/resource-budget.md`, `docs/roadmap.md`, `CHANGELOG.md`.
- [ ] **Step 1:** write the docs.
- [ ] **Step 2: Verify** `ctest --preset dev|asan|release`, `scripts/lint.sh`;
  `QT_QPA_PLATFORM=xcb benchmarks/measure.sh --check --runs 5 --seconds 40` (default) →
  `budget: OK`; with `font=system` and with `theme=light` → recorded only. Screenshots of
  `dark` and `light` under Xvfb for the maintainer.
- [ ] **Step 3: Commit** `docs: themes, font and clock options; budget`
