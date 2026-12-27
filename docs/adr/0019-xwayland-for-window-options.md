# 0019 — Start through XWayland when a window option needs it

- **Status:** Proposed
- **Date:** 2026-12-27
- **Deciders:** maintainer + agent session

## Context

On fluxland (a wlroots compositor) with `QT_QPA_PLATFORM=wayland;xcb`, `[Window] skipTaskbar`
and `alwaysOnTop` did nothing: qkrellm was a native Wayland window, and xdg-shell has no
request for either. Only wlr-layer-shell comes close; it would need a new dependency
(LayerShellQt), which the maintainer excluded for the 0.9.x series, or hand-written protocol
code. X11 has both requests, and qkrellm already sends them (ADR 0015).

## Decision

- Before `QApplication` is created, if `skipTaskbar` or `alwaysOnTop` is on and both
  `WAYLAND_DISPLAY` and `DISPLAY` are set, qkrellm puts `xcb` first in `QT_QPA_PLATFORM`
  (`platformForOptions()`, `src/app/windowsetup.*`). `wayland` stays as the fallback.
- The user's choice stands: a `QT_QPA_PLATFORM` without `xcb` is not changed, nor is one that
  does not start with Wayland; `-platform` overrides it all, as in any Qt program.
- With both options off nothing changes: a native Wayland window.
- The single-instance key stays the Wayland session's, so an instance started before the
  options changed is found.
- No new dependency or Qt module.

This settles the part of ADR 0008 about stacking and the taskbar.

## Consequences

- Works where the compositor honours `_NET_WM_STATE_ABOVE` and `_NET_WM_STATE_SKIP_TASKBAR`
  of X11 windows. fluxland does so after 2.0.3; before, it ignored them.
- The window's name for compositor rules is then its WM_CLASS (`qkrellm`), not the Wayland
  app_id (`io.github.ferion11.qkrellm`).
- XWayland windows can look blurred on scaled outputs, depending on the compositor.
- Changing the options in a native window needs a restart (the checkboxes' tooltip says so).
- In a Wayland session the configuration file is read twice at start.
- Revisit if a common Wayland protocol appears, or if layer-shell is accepted.
