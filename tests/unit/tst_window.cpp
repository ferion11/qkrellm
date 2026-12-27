// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/layershell.h"
#include "app/windowsetup.h"
#include "app/x11windowstate.h"
#include "core/config.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QMenu>
#include <QObject>
#include <QRegularExpression>
#include <QScreen>
#include <QSystemTrayIcon>
#include <QTemporaryDir>
#include <QTest>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

using qk::app::applyWindowOptions;
using qk::app::createAppMenu;
using qk::app::createTrayIcon;
using qk::app::loadWindowPosition;
using qk::app::saveWindowPosition;
using qk::app::windowFlagsFor;
using qk::app::X11StateMessage;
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
        // Not Qt::Tool: Fluxbox stacks a utility/transient window with its owner, which
        // defeats "always on top"; the taskbar is left through _NET_WM_STATE instead.
        QCOMPARE(windowFlagsFor({.skipTaskbar = true}, base) & Qt::WindowType_Mask, Qt::Window);
        QVERIFY(windowFlagsFor({.alwaysOnTop = true}, base).testFlag(Qt::WindowStaysOnTopHint));
    }

    void platformForWindowOptions()
    {
        using qk::app::platformForOptions;
        const WindowConfig off;
        const WindowConfig top{.alwaysOnTop = true};
        const WindowConfig skip{.skipTaskbar = true};
        using Platform = std::optional<QByteArray>;

        QCOMPARE(platformForOptions(top, "wayland;xcb", "wayland-0", ":0"),
                 Platform("xcb;wayland"));
        QCOMPARE(platformForOptions(skip, "wayland;xcb", "wayland-0", ":0"),
                 Platform("xcb;wayland"));
        QCOMPARE(platformForOptions(top, {}, "wayland-0", ":0"), Platform("xcb;wayland"));
        QCOMPARE(platformForOptions(top, "wayland-egl;wayland;xcb:a=b", "wayland-0", ":0"),
                 Platform("xcb:a=b;wayland-egl;wayland"));

        // Nothing asked for, or nothing to gain.
        QCOMPARE(platformForOptions(off, "wayland;xcb", "wayland-0", ":0"), Platform());
        QCOMPARE(platformForOptions(top, "xcb;wayland", "wayland-0", ":0"), Platform());
        QCOMPARE(platformForOptions(top, {}, {}, ":0"), Platform());
        QCOMPARE(platformForOptions(top, {}, "wayland-0", {}), Platform());
        // The user's choice stands.
        QCOMPARE(platformForOptions(top, "wayland", "wayland-0", ":0"), Platform());
        QCOMPARE(platformForOptions(top, "offscreen", "wayland-0", ":0"), Platform());
        QCOMPARE(platformForOptions(top, "offscreen;xcb", "wayland-0", ":0"), Platform());
    }

    void layerShellForPanelsOnly()
    {
        using qk::app::wantsLayerShell;
        QVERIFY(wantsLayerShell({.decorations = false, .skipTaskbar = true, .alwaysOnTop = true}));
        // Anything else is a normal window: a title bar, a taskbar entry, the usual stacking.
        QVERIFY(!wantsLayerShell({.decorations = true, .skipTaskbar = true, .alwaysOnTop = true}));
        QVERIFY(!wantsLayerShell({.decorations = false, .alwaysOnTop = true}));
        QVERIFY(!wantsLayerShell({.decorations = false, .skipTaskbar = true}));
        // Never without Wayland in the user's list.
        QVERIFY(!qk::app::layerShellAvailable("xcb"));
        QVERIFY(!qk::app::layerShellAvailable("offscreen"));
    }

    void layerPlacement()
    {
        using qk::app::clampMargin;
        using qk::app::LayerPlace;
        using qk::app::placeLayer;
        const QRect left(0, 0, 1920, 1080);
        const QRect right(1920, 0, 1280, 720);
        const QSize size(72, 500);

        QCOMPARE(clampMargin({-5, 30}, size, left.size()), QPoint(0, 30));
        QCOMPARE(clampMargin({1900, 900}, size, left.size()), QPoint(1848, 580));
        QCOMPARE(clampMargin({10, 10}, {72, 2000}, left.size()), QPoint(10, 0)); // taller

        // Saved: relative to its screen, and the same coordinates again.
        const auto onRight = placeLayer(QPoint(2000, 100), size, {left, right});
        QVERIFY(onRight == LayerPlace({.screen = right, .margin = {80, 100}}));
        QCOMPARE(onRight->position(), QPoint(2000, 100));
        // Sticking out of its screen: moved inside.
        QVERIFY(placeLayer(QPoint(1900, 0), size, {left}) ==
                LayerPlace({.screen = left, .margin = {1848, 0}}));
        // Nothing saved, or its screen is gone: top right of the primary screen.
        const LayerPlace corner{.screen = left, .margin = {1848, 0}};
        QVERIFY(placeLayer(std::nullopt, size, {left, right}) == corner);
        QVERIFY(placeLayer(QPoint(5000, 100), size, {left, right}) == corner);
        QVERIFY(!placeLayer(std::nullopt, size, {}));
    }

    void closingStillQuitsOutOfTaskbar()
    {
        // Qt clears WA_QuitOnClose on Tool windows: closing would leave an invisible process.
        for (const bool skipTaskbar : {false, true}) {
            QWidget window;
            applyWindowOptions(window, {.skipTaskbar = skipTaskbar});
            window.show();
            QVERIFY(window.testAttribute(Qt::WA_QuitOnClose));
            QCOMPARE(window.windowFlags() & Qt::WindowType_Mask, Qt::Window);
        }
    }

    void ewmhStateMessage()
    {
        // _NET_WM_STATE client message as EWMH defines it (what GKrellM sends).
        const X11StateMessage add = qk::app::netWmStateMessage(0x2a00007, 300, true, 301, 302);
        QCOMPARE(add.responseType, std::uint8_t{33}); // ClientMessage
        QCOMPARE(add.format, std::uint8_t{32});
        QCOMPARE(add.window, std::uint32_t{0x2a00007});
        QCOMPARE(add.type, std::uint32_t{300});
        QCOMPARE(add.data[0], std::uint32_t{1}); // _NET_WM_STATE_ADD
        QCOMPARE(add.data[1], std::uint32_t{301});
        QCOMPARE(add.data[2], std::uint32_t{302});
        QCOMPARE(add.data[3], std::uint32_t{1}); // source: a normal application
        QCOMPARE(qk::app::netWmStateMessage(1, 300, false, 301, 0).data[0], std::uint32_t{0});
        QCOMPARE(sizeof(X11StateMessage), std::size_t{32}); // an X11 event is 32 bytes
    }

    void statesOffX11AreNoOp()
    {
        QWidget window; // offscreen platform: nothing to send, no crash
        QVERIFY(
            !qk::app::requestX11WindowStates(window, {.skipTaskbar = true, .alwaysOnTop = true}));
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

    void placeOnScreens_data()
    {
        QTest::addColumn<QPoint>("saved");
        QTest::addColumn<std::optional<QPoint>>("placed");
        QTest::newRow("inside") << QPoint(10, 10) << std::optional(QPoint(10, 10));
        // Overlaps the first screen by 70 px and the second by 30: kept on the first.
        QTest::newRow("across the edge") << QPoint(1850, 10) << std::optional(QPoint(1820, 10));
        QTest::newRow("past the corner") << QPoint(3150, 900) << std::optional(QPoint(3100, 624));
        QTest::newRow("on no screen") << QPoint(5000, 5000) << std::optional<QPoint>();
        QTest::newRow("above and left") << QPoint(-50, -50) << std::optional(QPoint(0, 0));
    }

    void placeOnScreens()
    {
        QFETCH(QPoint, saved);
        QFETCH(std::optional<QPoint>, placed);
        const QList<QRect> screens{QRect(0, 0, 1920, 1080), QRect(1920, 0, 1280, 1024)};
        QCOMPARE(qk::app::placeOnScreens(saved, QSize(100, 400), screens), placed);
    }

    void placeLargerThanTheScreen()
    {
        const QList<QRect> screens{QRect(0, 0, 800, 600)};
        QCOMPARE(qk::app::placeOnScreens(QPoint(100, 100), QSize(100, 900), screens),
                 std::optional(QPoint(100, 0)));
    }

    void stateNotWrittenWhenUnchanged()
    {
        // The initial move to the saved place is not a move worth a write; a real one is.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("state.ini"));
        QVERIFY(saveWindowPosition(path, QPoint(10, 10)));
        QWidget window;
        window.resize(50, 50);
        qk::app::keepWindowPosition(window, path, std::chrono::milliseconds(50));
        QCOMPARE(window.pos(), QPoint(10, 10));
        QVERIFY(QFile::remove(path));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::qWait(200);
        QVERIFY(!QFile::exists(path));
        window.move(30, 40);
        QTRY_COMPARE(loadWindowPosition(path, kAlways), std::optional(QPoint(30, 40)));
    }

    void restoredAtTheRightEdgeKeepsItsPlace()
    {
        // A hidden window has Qt's default size until its layout runs: the placement must use
        // the real (fixed) size, or a window docked at the right edge jumps left on start.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("state.ini"));
        const QRect screen = QGuiApplication::primaryScreen()->availableGeometry();
        const QPoint saved(screen.right() + 1 - 70, screen.top() + 10);
        QVERIFY(saveWindowPosition(path, saved));
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        layout->setSizeConstraint(QLayout::SetFixedSize);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* content = new QWidget;
        content->setFixedSize(70, 100);
        layout->addWidget(content);
        qk::app::keepWindowPosition(window, path, std::chrono::milliseconds(50));
        QCOMPARE(window.pos(), saved);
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

    void menuOrder()
    {
        QWidget parent;
        const auto texts = [](const QMenu* menu) {
            QStringList list;
            for (const QAction* action : menu->actions()) {
                list << action->text();
            }
            return list;
        };
        QCOMPARE(texts(createAppMenu(
                     &parent, [] {}, [] {})),
                 QStringList({QStringLiteral("Preferences\u2026"),
                              QStringLiteral("About qkrellm\u2026"), QStringLiteral("Quit")}));
        QCOMPARE(texts(createAppMenu(&parent)), QStringList({QStringLiteral("Quit")}));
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
        // Ctrl+Q works on the window itself, without opening the menu.
        QCOMPARE((*quit)->shortcut(), QKeySequence(QKeySequence::Quit));
        QVERIFY(parent.actions().contains(*quit));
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
