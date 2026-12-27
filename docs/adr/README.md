# Architecture Decision Records

One file per decision, numbered, never rewritten after acceptance — supersede instead.
Create new ones with the `adr` skill (or copy `0000-template.md`) and add a row here.

| # | Decision | Status |
|---|---|---|
| [0001](0001-record-architecture-decisions.md) | Record architecture decisions as ADRs | Accepted |
| [0002](0002-cpp20-cmake-qt-modules.md) | C++20, CMake presets, Qt ≥ 6.5 limited to Core/Gui/Widgets | Accepted |
| [0003](0003-qwidgets-qpainter-ui.md) | UI with QWidgets + QPainter, no QML | Accepted |
| [0004](0004-stable-c-plugin-abi.md) | Stable versioned C plugin ABI with header-only C++ wrapper | Accepted (v0 status and licence question superseded by 0017) |
| [0005](0005-linux-only-procfs-sysfs.md) | Linux only, read /proc and /sys directly | Accepted |
| [0006](0006-resource-budget-is-a-requirement.md) | The resource budget is a tested requirement | Accepted (CPU limit amended by 0013) |
| [0007](0007-config-and-theme-formats.md) | INI config via QSettings; own simple theme format | Accepted (images/SVG superseded by 0016) |
| [0008](0008-wayland-window-placement.md) | Wayland window placement is an open risk, decided in M5 | Superseded by 0019 |
| [0009](0009-no-gkrellm-compatibility.md) | No GKrellM theme or gkrellmd protocol compatibility | Accepted |
| [0010](0010-out-of-tree-builds-in-tmp.md) | All local build/test/bench output lives in /tmp/qkrellm | Accepted |
| [0011](0011-bitmap-text-by-default.md) | Panels use bitmap glyph atlases; system fonts opt-in | Accepted |
| [0012](0012-chart-autoscale-power-of-two.md) | Rate charts autoscale to a power-of-two ceiling | Accepted |
| [0013](0013-idle-cpu-budget-2-permille.md) | Idle CPU budget 2 ‰ with the default monitor set (amends 0006) | Accepted |
| [0014](0014-tray-icon-outside-budget.md) | Tray icon optional, off by default, outside the budget | Accepted |
| [0015](0015-ewmh-states-through-loaded-libxcb.md) | Request EWMH window states through the libxcb Qt already loaded | Accepted |
| [0016](0016-themes-are-colours-and-sizes.md) | Themes are colours and sizes, without images (supersedes part of 0007) | Accepted |
| [0017](0017-freeze-plugin-abi-v1.md) | Freeze the plugin ABI at v1.0; headers under GPL with a plugin exception | Accepted |
| [0018](0018-single-instance-by-lock-and-socket.md) | One instance per user and display by default: file lock and datagram socket | Accepted |
| [0019](0019-wayland-window-options.md) | Wayland: a layer-shell panel (optional LayerShellQt), else XWayland, for the window options | Accepted |
