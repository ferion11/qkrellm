// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/windowsetup.h"
#include "core/config.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QMenu>
#include <QObject>
#include <QRegularExpression>
#include <QSystemTrayIcon>
#include <QTemporaryDir>
#include <QTest>
#include <QWidget>

#include <algorithm>

using qk::app::applyWindowOptions;
using qk::app::createAppMenu;
using qk::app::createTrayIcon;
using qk::app::loadWindowPosition;
using qk::app::saveWindowPosition;
using qk::app::windowFlagsFor;
using qk::core::WindowConfig;

namespace {

const auto kAlways = [](QPoint) { return true; };
const auto kNever = [](QPoint) { return false; };

class TestWindow final : public QObject
{
    Q_OBJECT

private slots:
    void flagsFromConfig()
    {
        const Qt::WindowFlags base = Qt::Window;
        const WindowConfig defaults;
        const Qt::WindowFlags none = windowFlagsFor(defaults, base);
        QVERIFY(!none.testFlag(Qt::FramelessWindowHint));
        QVERIFY(!none.testFlag(Qt::WindowStaysOnTopHint));
        QCOMPARE(none & Qt::WindowType_Mask, Qt::Window);

        QVERIFY(windowFlagsFor({.decorations = false}, base).testFlag(Qt::FramelessWindowHint));
        QCOMPARE(windowFlagsFor({.skipTaskbar = true}, base) & Qt::WindowType_Mask, Qt::Tool);
        QVERIFY(windowFlagsFor({.alwaysOnTop = true}, base).testFlag(Qt::WindowStaysOnTopHint));
    }

    void closingStillQuitsOutOfTaskbar()
    {
        // Qt clears WA_QuitOnClose on Tool windows: closing would leave an invisible process.
        for (const bool skipTaskbar : {false, true}) {
            QWidget window;
            applyWindowOptions(window, {.skipTaskbar = skipTaskbar});
            window.show();
            QVERIFY(window.testAttribute(Qt::WA_QuitOnClose));
            QCOMPARE(window.windowFlags() & Qt::WindowType_Mask,
                     skipTaskbar ? Qt::Tool : Qt::Window);
        }
    }

    void positionRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("sub/dir/state.ini"));
        QVERIFY(saveWindowPosition(path, QPoint(120, 340)));
        QCOMPARE(loadWindowPosition(path, kAlways), std::optional(QPoint(120, 340)));
    }

    void positionOffScreenIgnored()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("state.ini"));
        QVERIFY(saveWindowPosition(path, QPoint(5000, 5000)));
        QVERIFY(!loadWindowPosition(path, kNever));
    }

    void positionMissingOrGarbage()
    {
        QTemporaryDir dir;
        QVERIFY(!loadWindowPosition(dir.filePath(QStringLiteral("absent.ini")), kAlways));
        const QString path = dir.filePath(QStringLiteral("state.ini"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[Window]\nposition=abc\n");
        f.close();
        QVERIFY(!loadWindowPosition(path, kAlways));
    }

    void saveFailsGracefully()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("plain"));
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("window position")));
        QVERIFY(!saveWindowPosition(file + QStringLiteral("/x/state.ini"), QPoint(1, 2)));
    }

    void quitAlwaysReachable()
    {
        QWidget parent;
        QMenu* menu = createAppMenu(&parent);
        QVERIFY(menu != nullptr);
        const auto actions = menu->actions();
        const auto quit = std::ranges::find_if(
            actions, [](const QAction* a) { return a->text().contains(QStringLiteral("Quit")); });
        QVERIFY(quit != actions.end());
        QVERIFY((*quit)->isEnabled());
        // Triggering it would quit the test runner; the connection is checked by hand.
    }

    void trayCreatedEvenWithoutTrayYet()
    {
        // The offscreen platform has no system tray, like a session where qkrellm starts
        // before the window manager's tray: the icon is still created (Qt docks it once a tray
        // appears), with the shared menu, and nothing crashes.
        QWidget window;
        QMenu* menu = createAppMenu(&window);
        const QSystemTrayIcon* tray = createTrayIcon(window, menu);
        QVERIFY(tray != nullptr);
        QCOMPARE(tray->contextMenu(), menu);
    }

    void appIconLoads()
    {
        QVERIFY(!QIcon(QStringLiteral(":/qkrellm/icons/qkrellm-64.png")).isNull());
    }
};

} // namespace

QTEST_MAIN(TestWindow)
#include "tst_window.moc"
