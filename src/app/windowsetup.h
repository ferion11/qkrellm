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
/// the Tool window type to stay out of the taskbar, WindowStaysOnTopHint. X11 honours them;
/// on Wayland they are hints (ADR 0008).
[[nodiscard]] Qt::WindowFlags windowFlagsFor(const core::WindowConfig& config,
                                             Qt::WindowFlags base);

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

/// The menu shared by the window's right click and the tray icon: Quit (Preferences comes
/// with the preferences window). Owned by `parent`.
[[nodiscard]] QMenu* createAppMenu(QWidget* parent);

/// The application icon (:/qkrellm/icons/qkrellm-64.png, rendered once from the SVG in
/// packaging/: no SVG support at run time).
[[nodiscard]] QIcon appIcon();

/// A tray icon with `menu`, or nullptr when there is no system tray (no StatusNotifier host
/// nor XEmbed tray). A left click shows or hides `window`. Owned by `window`. Optional and off
/// by default: outside the resource budget (ADR 0014).
QSystemTrayIcon* createTrayIcon(QWidget& window, QMenu* menu);

} // namespace qk::app
