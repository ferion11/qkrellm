// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/config.h"

#include <QByteArray>
#include <QIcon>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>
#include <Qt>

#include <chrono>
#include <functional>
#include <optional>

class QMenu;
class QSystemTrayIcon;
class QWidget;

namespace qk::app {

/// Qt window flags for `config` on top of `base`: FramelessWindowHint without decorations,
/// WindowStaysOnTopHint. Staying out of the taskbar (and, on X11, on top) is requested from
/// the window manager by requestX11WindowStates(); Wayland has neither (platformForOptions()).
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

/// Where a window of `frame` size saved at `saved` goes on screens with `available`
/// geometries: std::nullopt when it overlaps none (a monitor that is gone), otherwise moved
/// the least so that it lies inside the screen it overlaps most (top-left aligned when larger
/// than that screen).
[[nodiscard]] std::optional<QPoint> placeOnScreens(QPoint saved, QSize frame,
                                                   const QList<QRect>& available);

/// The QT_QPA_PLATFORM to start with in a Wayland session so that `config` works: Wayland has
/// no request for "above the others" or "not in the taskbar", X11 (through XWayland) does.
/// `requested` is QT_QPA_PLATFORM as the user set it; the result is the same list with xcb
/// first, or std::nullopt to leave it alone: neither option is on, this is not a Wayland
/// session with an X display, or the user's list has no xcb (ADR 0019).
[[nodiscard]] std::optional<QByteArray> platformForOptions(const core::WindowConfig& config,
                                                           const QByteArray& requested,
                                                           const QByteArray& waylandDisplay,
                                                           const QByteArray& display);

/// The platform is Wayland ("wayland", "wayland-egl", ...): the compositor places windows.
[[nodiscard]] bool isWayland();

/// Moves `window` to its position saved in `statePath` (placed on the current screens) and
/// saves it again at quit and `delay` after the window moves (one write per drag, also when
/// the session ends without aboutToQuit); nothing is written while the position is the one
/// last saved or restored.
void keepWindowPosition(QWidget& window, const QString& statePath,
                        std::chrono::milliseconds delay = std::chrono::seconds(2));

/// The menu shared by the window's right click and the tray icon: "Preferences…" (when
/// `onPreferences` is set), "About qkrellm…" (when `onAbout` is set) and "Quit" (Ctrl+Q,
/// also added to `parent` so that the shortcut works without the menu). Owned by `parent`.
[[nodiscard]] QMenu* createAppMenu(QWidget* parent, std::function<void()> onPreferences = {},
                                   std::function<void()> onAbout = {});

/// The application icon (:/qkrellm/icons/qkrellm-64.png, rendered once from the SVG in
/// packaging/: no SVG support at run time).
[[nodiscard]] QIcon appIcon();

/// A tray icon with `menu`; shown as soon as a system tray exists (now or later). A left click
/// shows or hides `window`. Owned by `window`. Optional and off by default: outside the
/// resource budget (ADR 0014).
QSystemTrayIcon* createTrayIcon(QWidget& window, QMenu* menu);

} // namespace qk::app
