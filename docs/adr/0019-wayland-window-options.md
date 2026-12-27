# 0019 — Meet the window options on Wayland with layer-shell, else XWayland

- **Status:** Accepted
- **Date:** 2026-12-27
- **Deciders:** maintainer + agent session

## Context

On fluxland (a wlroots compositor) with `QT_QPA_PLATFORM=wayland;xcb`, `[Window] skipTaskbar`
and `alwaysOnTop` did nothing: qkrellm was a native Wayland window, and xdg-shell has no
request for either. Two things do offer them:

- X11 through XWayland, with the requests qkrellm already sends (ADR 0015);
- wlr-layer-shell, a surface of a layer rather than a window. Qt needs a shell integration for
  it; LayerShellQt is the maintained one. The maintainer moved to fluxland and accepted an
  **optional** Wayland dependency (2026-12-27).

A layer surface has no title bar, no taskbar entry and no "normal" stacking, so it can only
stand for one combination of the options.

## Decision

- Build option `QKRELLM_WAYLAND`, **off** by default and never detected silently. It links
  LayerShellQt (≥ 6.6) and libwayland-client. No Qt module is added to the binary's own
  (`budget.qt_modules` unchanged).
- Before `QApplication` is created (it chooses the platform), when `WAYLAND_DISPLAY` is set:
  1. `decorations=false`, `alwaysOnTop=true`, `skipTaskbar=true`, the option built in,
     `QT_QPA_PLATFORM` empty or starting with Wayland, and a compositor with
     `zwlr_layer_shell_v1`: a surface of the **top** layer (`src/app/layershell.*`);
  2. else, either option on, `DISPLAY` set and `QT_QPA_PLATFORM` empty or listing `xcb` after
     Wayland: `xcb` goes first (`platformForOptions()`), `wayland` stays as the fallback;
  3. else a normal native window.
- The user's choice stands: a `QT_QPA_PLATFORM` without `xcb` never goes to XWayland, and
  `-platform` overrides it all.
- The layer surface is anchored top left and placed by its margins, in the coordinates and the
  file the X11 position uses. It takes no space (exclusive zone -1).
- Dragging changes the margins. Pointer positions are relative to the surface, which moves, so
  those that arrive before the compositor handled the last move (`wl_display.sync`) are left
  out.
- The single-instance key is the Wayland session's in all three cases.

This settles ADR 0008 for stacking, the taskbar and placement.

## Consequences

- XWayland works where the compositor honours `_NET_WM_STATE_ABOVE` and
  `_NET_WM_STATE_SKIP_TASKBAR` of X11 windows. fluxland does so after 2.0.3; the layer surface
  works with 2.0.3 too.
- Compositor window rules see the WM_CLASS (`qkrellm`) through XWayland, and nothing for the
  layer surface, which is on every workspace.
- Dragging the layer surface assumes that the compositor reports positions relative to where the
  surface is now, as fluxland does. Checked on fluxland only: a compositor that keeps the origin
  of the press would move it too far.
- Changing the options needs a restart (the checkboxes' tooltip says so); the configuration file
  is read twice at start in a Wayland session.
- CI builds the option on Arch; its behaviour is checked by hand on a headless fluxland. The
  placement arithmetic has unit tests.
- Revisit if xdg-shell gains these requests.
