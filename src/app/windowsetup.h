// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/config.h"

#include <QIcon>
#include <QPoint>
#include <QString>
#include <Qt>

#include <functional>
#include <optional>

class QMenu;
class QSystemTrayIcon;
class QWidget;

namespace qk::app {

/// Qt window flags for `config` on top of `base`: FramelessWindowHint without decorations,
/// WindowStaysOnTopHint. Staying out of the taskbar (and, on X11, on top) is requested from
/// the window manager by requestX11WindowStates(); on Wayland these are hints (ADR 0008).
[[nodiscard]] Qt::WindowFlags windowFlagsFor(const core::WindowConfig& config,
                                             Qt::WindowFlags base);

/// Applies windowFlagsFor() to `window` (before it is shown); closing it still quits the
/// application even as a Tool window, which Qt would otherwise exempt.
void applyWindowOptions(QWidget& window, const core::WindowConfig& config);

/// $XDG_STATE_HOME/qkrellm/state.ini (default ~/.local/state/qkrellm/state.ini): runtime
/// state such as the window position, kept out of qkrellm.conf (which only the user's
/// settings change).
[[nodiscard]] QString defaultStatePath();

/// The saved top-left position, if there is one and `onScreen` accepts it (default: a screen
/// contains it), so a window is never restored onto a monitor that is gone.
[[nodiscard]] std::optional<QPoint>
loadWindowPosition(const QString& statePath, const std::function<bool(QPoint)>& onScreen = {});

/// Saves [Window] position (creating the directory); false and a warning on failure.
bool saveWindowPosition(const QString& statePath, QPoint position);

/// The menu shared by the window's right click and the tray icon: "Preferences…" (when
/// `onPreferences` is set) and "Quit". Owned by `parent`.
[[nodiscard]] QMenu* createAppMenu(QWidget* parent, std::function<void()> onPreferences = {});

/// The application icon (:/qkrellm/icons/qkrellm-64.png, rendered once from the SVG in
/// packaging/: no SVG support at run time).
[[nodiscard]] QIcon appIcon();

/// A tray icon with `menu`; shown as soon as a system tray exists (now or later). A left click
/// shows or hides `window`. Owned by `window`. Optional and off by default: outside the
/// resource budget (ADR 0014).
QSystemTrayIcon* createTrayIcon(QWidget& window, QMenu* menu);

} // namespace qk::app
