// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/windowsetup.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeySequence>
#include <QMenu>
#include <QScreen>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QWidget>

#include <algorithm>

namespace qk::app {

namespace {
constexpr auto kPositionKey = "Window/position";

/// Saves the window position `delay` after Move events, and at quit, unless unchanged.
class PositionKeeper final : public QObject
{
public:
    PositionKeeper(QWidget& window, QString statePath, std::optional<QPoint> saved,
                   std::chrono::milliseconds delay)
        : QObject(&window)
        , m_window(window)
        , m_path(std::move(statePath))
        , m_saved(saved)
    {
        m_timer.setSingleShot(true);
        m_timer.setInterval(delay);
        connect(&m_timer, &QTimer::timeout, this, &PositionKeeper::save);
        connect(qApp, &QCoreApplication::aboutToQuit, this, &PositionKeeper::save);
        window.installEventFilter(this);
    }

    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Move) {
            m_timer.start();
        }
        return QObject::eventFilter(watched, event);
    }

private:
    void save()
    {
        const QPoint position = m_window.pos();
        if (m_saved == position) {
            return;
        }
        if (saveWindowPosition(m_path, position)) {
            m_saved = position;
        }
    }

    QWidget& m_window;
    QString m_path;
    std::optional<QPoint> m_saved;
    QTimer m_timer;
};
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

std::optional<QPoint> placeOnScreens(QPoint saved, QSize frame, const QList<QRect>& available)
{
    const QRect window(saved, frame);
    const QRect* best = nullptr;
    long long bestArea = 0;
    for (const QRect& screen : available) {
        const QRect overlap = screen.intersected(window);
        const long long area =
            overlap.isEmpty() ? 0 : static_cast<long long>(overlap.width()) * overlap.height();
        if (area > bestArea) {
            best = &screen;
            bestArea = area;
        }
    }
    if (best == nullptr) {
        return std::nullopt;
    }
    // Clamp so the frame fits; a frame larger than the screen keeps the top-left corner in.
    const int x = std::max(best->left(), std::min(saved.x(), best->right() + 1 - frame.width()));
    const int y = std::max(best->top(), std::min(saved.y(), best->bottom() + 1 - frame.height()));
    return QPoint(x, y);
}

std::optional<QByteArray> platformForOptions(const core::WindowConfig& config,
                                             const QByteArray& requested,
                                             const QByteArray& waylandDisplay,
                                             const QByteArray& display)
{
    if ((!config.alwaysOnTop && !config.skipTaskbar) || waylandDisplay.isEmpty() ||
        display.isEmpty()) {
        return std::nullopt;
    }
    if (requested.isEmpty()) {
        return QByteArrayLiteral("xcb;wayland"); // Qt tries them in order
    }
    // "name[:arguments];name...": the entries keep their arguments.
    QList<QByteArray> platforms = requested.split(';');
    const auto xcb = std::find_if(platforms.begin(), platforms.end(), [](const QByteArray& p) {
        return p == "xcb" || p.startsWith("xcb:");
    });
    if (xcb == platforms.end() || !platforms.front().startsWith("wayland")) {
        return std::nullopt;
    }
    platforms.move(xcb - platforms.begin(), 0);
    return platforms.join(';');
}

bool isWayland()
{
    return QGuiApplication::platformName().startsWith(u"wayland");
}

void keepWindowPosition(QWidget& window, const QString& statePath, std::chrono::milliseconds delay)
{
    const auto saved = loadWindowPosition(statePath, [](QPoint) { return true; });
    std::optional<QPoint> placed;
    if (saved) {
        QList<QRect> available;
        const QList<QScreen*> screens = QGuiApplication::screens();
        for (const QScreen* screen : screens) {
            available.append(screen->availableGeometry());
        }
        // Not shown yet: until its layout runs the window has Qt's default size (640 px wide),
        // which would pull a window docked at the right edge to the left.
        window.adjustSize();
        placed = placeOnScreens(*saved, window.frameGeometry().size(), available);
        if (placed) {
            window.move(*placed);
        }
    }
    // Only a position that differs from the file's is written; a placement that moved the
    // window (another screen layout) counts as different, so it is saved after the delay.
    new PositionKeeper(window, statePath, saved, delay);
}

QMenu* createAppMenu(QWidget* parent, std::function<void()> onPreferences,
                     std::function<void()> onAbout)
{
    auto* menu = new QMenu(parent);
    if (onPreferences) {
        const QAction* prefs =
            menu->addAction(QCoreApplication::translate("qkrellm", "Preferences\u2026"));
        QObject::connect(prefs, &QAction::triggered, menu, std::move(onPreferences));
    }
    if (onAbout) {
        const QAction* about =
            menu->addAction(QCoreApplication::translate("qkrellm", "About qkrellm\u2026"));
        QObject::connect(about, &QAction::triggered, menu, std::move(onAbout));
    }
    QAction* quit = menu->addAction(QCoreApplication::translate("qkrellm", "Quit"));
    quit->setShortcut(QKeySequence::Quit);
    quit->setShortcutContext(Qt::WindowShortcut);
    QObject::connect(quit, &QAction::triggered, qApp, &QCoreApplication::quit);
    if (parent != nullptr) {
        parent->addAction(quit); // Ctrl+Q without opening the menu
    }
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
