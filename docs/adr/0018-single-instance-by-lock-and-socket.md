# 0018 — One instance per user and display, by file lock and datagram socket

- **Status:** Accepted
- **Date:** 2026-12-25
- **Deciders:** maintainer + agent session

## Context

qkrellm restores its saved window position, so starting it twice puts the second window
exactly on top of the first and the user does not notice that several run. The maintainer
asked for a single instance by default, with an option to allow several.

QtDBus and QtNetwork (`QLocalServer`) are not allowed modules (ADR 0002). A pid file goes
stale after a crash.

## Decision

- `[General] singleInstance` (default `true`). When another instance runs, a new launch asks
  it to show and raise its window, prints a message and exits with status 0.
- The running instance holds an `flock()` on `$XDG_RUNTIME_DIR/qkrellm-<display>.lock`. The
  kernel releases it however the process ends. The lock file is never removed (removing it
  would race with another launch).
- The request is a datagram to `qkrellm-<display>.sock`, watched with a `QSocketNotifier`.
- `<display>` is the platform with the X11 or Wayland display: another session, or a test
  server, has its own instance.
- The lock is taken also with `singleInstance=false`, so a later launch with the option on
  finds that instance.
- If the lock file cannot be used, qkrellm starts normally.
- `--exit-after-first-paint` (benchmarks, smoke tests) ignores all of this.

## Consequences

- No new Qt module, no timer and no work per tick: two file descriptors and one notifier.
- On X11 the window manager may refuse to give focus and only mark the window; on Wayland the
  compositor decides whether the window is raised (ADR 0008).
- A launch with another `--config` is refused too unless that file has `singleInstance=false`.
- qkrellm 0.9.0 takes no lock: it is not noticed while it still runs after an upgrade.
