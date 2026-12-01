# 0014 — Make the tray icon optional, off by default and outside the resource budget

- **Status:** Accepted
- **Date:** 2026-11-30
- **Deciders:** maintainer + agent session

## Context

The maintainer wants a tray icon (Preferences, Quit) for a window without decorations that is
kept out of the taskbar (M3 design, section 6.5). `QSystemTrayIcon` is in QtWidgets, but
showing it talks to the panel over D-Bus (StatusNotifierItem) or XEmbed: a D-Bus connection
and its thread, an icon window, and the panel's own work. Its cost depends on the desktop,
not on qkrellm, and the resource budget (ADR 0006, 0013) is checked with the default
configuration.

Measured on the reference laptop (Fluxbox/Xorg, XEmbed tray, release, xcb, 2 × 3 runs ×
40 s, alternated with the default configuration in the same session):

| | startup | private | CPU median |
|---|---|---|---|
| default (no tray) | 52–56 ms | 3.0 MiB | 1.70 / 1.93 ‰ |
| `trayIcon=true` | 99–103 ms | 3.0 MiB (+~70 KiB) | 1.62 / 1.74 ‰ |

The CPU difference is below the session's noise (an A/B of the same build against `main`
gave 1.21 ‰ minutes later); startup grows by ~45 ms (tray negotiation).

## Decision

- The tray icon is an option, `[Window] trayIcon`, **off by default**.
- It is **outside the resource budget**: `benchmarks/measure.sh --check` and CI keep measuring
  the default configuration; the tray's cost is measured and recorded in
  `docs/resource-budget.md`, not enforced.
- No D-Bus or tray code of our own: Qt's `QSystemTrayIcon`; when no tray exists, no icon and a
  warning, and the window's right-click menu offers the same actions.

## Consequences

- Users who want the icon turn it on; the default stays within budget on any desktop.
- The binary still links only Core/Gui/Widgets (`budget.qt_modules`); libQt6DBus is loaded
  indirectly by QtGui, as before.
- Revisit if a later Qt makes the tray cheap everywhere, or if users need it by default (that
  would need the budget checked with the tray on).
