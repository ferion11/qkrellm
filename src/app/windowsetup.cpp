// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/windowsetup.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMenu>
#include <QScreen>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QWidget>

namespace qk::app {

namespace {
constexpr auto kPositionKey = "Window/position";
} // namespace

Qt::WindowFlags windowFlagsFor(const core::WindowConfig& config, Qt::WindowFlags base)
{
    // skipTaskbar is not a flag: Qt::Tool would make a utility window, transient for a hidden
    // leader, which Fluxbox keeps in its owner's layer (no "always on top"). It is requested
    // with _NET_WM_STATE_SKIP_TASKBAR instead (requestX11WindowStates).
    Qt::WindowFlags flags = base;
    flags.setFlag(Qt::FramelessWindowHint, !config.decorations);
    flags.setFlag(Qt::WindowStaysOnTopHint, config.alwaysOnTop);
    return flags;
}

void applyWindowOptions(QWidget& window, const core::WindowConfig& config)
{
    window.setWindowFlags(windowFlagsFor(config, window.windowFlags()));
    // setWindowFlags() clears this for Tool windows (skipTaskbar): closing the window would
    // leave an invisible process. Closing quits, with or without the taskbar entry.
    window.setAttribute(Qt::WA_QuitOnClose, true);
}

QString defaultStatePath()
{
    QString base = qEnvironmentVariable("XDG_STATE_HOME");
    if (base.isEmpty() || QDir::isRelativePath(base)) { // the spec ignores relative paths
        base = QDir::homePath() + QStringLiteral("/.local/state");
    }
    return base + QStringLiteral("/qkrellm/state.ini");
}

std::optional<QPoint> loadWindowPosition(const QString& statePath,
                                         const std::function<bool(QPoint)>& onScreen)
{
    if (!QFileInfo::exists(statePath)) {
        return std::nullopt;
    }
    const QSettings state(statePath, QSettings::IniFormat);
    const QVariant value = state.value(kPositionKey);
    if (value.typeId() != QMetaType::QPoint) {
        return std::nullopt; // absent, or "position=abc": not written by us
    }
    const QPoint position = value.toPoint();
    const bool visible =
        onScreen ? onScreen(position) : QGuiApplication::screenAt(position) != nullptr;
    return visible ? std::optional(position) : std::nullopt;
}

bool saveWindowPosition(const QString& statePath, QPoint position)
{
    if (!QDir().mkpath(QFileInfo(statePath).absolutePath())) {
        qWarning("qkrellm: cannot save the window position: cannot create %s",
                 qPrintable(QFileInfo(statePath).absolutePath()));
        return false;
    }
    QSettings state(statePath, QSettings::IniFormat);
    state.setValue(kPositionKey, position);
    state.sync();
    if (state.status() != QSettings::NoError) {
        qWarning("qkrellm: cannot save the window position to %s", qPrintable(statePath));
        return false;
    }
    return true;
}

QMenu* createAppMenu(QWidget* parent, std::function<void()> onPreferences)
{
    auto* menu = new QMenu(parent);
    if (onPreferences) {
        const QAction* prefs =
            menu->addAction(QCoreApplication::translate("qkrellm", "Preferences\u2026"));
        QObject::connect(prefs, &QAction::triggered, menu, std::move(onPreferences));
    }
    const QAction* quit = menu->addAction(QCoreApplication::translate("qkrellm", "Quit"));
    QObject::connect(quit, &QAction::triggered, qApp, &QCoreApplication::quit);
    return menu;
}

QIcon appIcon()
{
    return QIcon(QStringLiteral(":/qkrellm/icons/qkrellm-64.png"));
}

QSystemTrayIcon* createTrayIcon(QWidget& window, QMenu* menu)
{
    // Created even when no tray exists yet (qkrellm started before the window manager's
    // tray, e.g. from ~/.fluxbox/startup): Qt docks the icon once a tray appears.
    auto* tray = new QSystemTrayIcon(appIcon(), &window);
    tray->setToolTip(QStringLiteral("qkrellm"));
    tray->setContextMenu(menu);
    QObject::connect(tray, &QSystemTrayIcon::activated, &window,
                     [&window](QSystemTrayIcon::ActivationReason reason) {
                         if (reason == QSystemTrayIcon::Trigger) {
                             window.setVisible(!window.isVisible());
                         }
                     });
    tray->show();
    return tray;
}

} // namespace qk::app
