# 0015 — Request EWMH window states through the libxcb Qt already loaded

- **Status:** Accepted
- **Date:** 2026-12-01
- **Deciders:** maintainer + agent session

## Context

`[Window] skipTaskbar` and `alwaysOnTop` (M3 slice 3) were first done with Qt alone:
`Qt::Tool` (a utility window, transient for a hidden leader) to leave the taskbar and
`Qt::WindowStaysOnTopHint`. On the maintainer's Fluxbox/Xorg neither worked: Fluxbox ignored
the `_NET_WM_STATE` property Qt wrote before mapping, and a transient window stays in its
owner's layer. Qt has no API for `_NET_WM_STATE_SKIP_TASKBAR` or for sending state requests.

GKrellM, where both options work on the same desktop, sends EWMH `_NET_WM_STATE`
ClientMessages to the root window for a mapped window. A manual test (`wmctrl -b add,...`,
the same message) made Fluxbox apply and record `_NET_WM_STATE_ABOVE` and
`_NET_WM_STATE_SKIP_TASKBAR`.

## Decision

- The window stays a normal one (no `Qt::Tool`).
- On X11, qkrellm sends `_NET_WM_STATE` add/remove requests for `_NET_WM_STATE_SKIP_TASKBAR`
  and `_NET_WM_STATE_ABOVE` + `_NET_WM_STATE_STAYS_ON_TOP` (the older name, as GKrellM does)
  each time the window is mapped again and when the options change
  (`src/app/x11windowstate.*`).
- The xcb functions come from the libxcb that Qt's xcb platform plugin already loaded
  (`dlopen("libxcb.so.1", RTLD_NOLOAD)` + `dlsym`); `<xcb/xcb.h>` is used for types only. The
  binary links nothing new (`budget.qt_modules` unchanged); without the headers, without Qt's
  xcb support, or on another platform the code is a no-op.

## Consequences

- Works on Fluxbox (checked: the window manager records both states) and on any EWMH window
  manager; Wayland is unchanged (ADR 0008).
- CI's Ubuntu jobs install `libxcb1-dev` for the header (Arch's libxcb ships it).
- If a future Qt offers these states, replace this code with the Qt API.
