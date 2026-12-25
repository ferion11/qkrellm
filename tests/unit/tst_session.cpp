// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocprobe.h"
#include "app/session.h"
#include "core/config.h"
#include "core/metricregistry.h"
#include "core/sampler.h"
#include "core/version.h"
#include "ui/aboutdialog.h"
#include "ui/bitmaptextrenderer.h"
#include "ui/chartwidget.h"
#include "ui/mainwindow.h"
#include "ui/panel.h"
#include "ui/preferencesdialog.h"
#include "ui/systemfonttextrenderer.h"

#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLabel>
#include <QObject>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QSystemTrayIcon>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>

using qk::app::AppSession;
using qk::core::Config;
using qk::core::defaultConfig;
using qk::core::PanelKind;

namespace {

Config onlyKinds(const std::vector<PanelKind>& kinds)
{
    Config c = defaultConfig();
    for (auto& p : c.panels) {
        p.enabled = false;
    }
    for (const PanelKind k : kinds) {
        c.panel(k).enabled = true;
    }
    return c;
}

QAction* actionNamed(const QWidget& w, const QString& text)
{
    const auto actions = w.actions();
    const auto it =
        std::ranges::find_if(actions, [&](const QAction* a) { return a->text().startsWith(text); });
    return it == actions.end() ? nullptr : *it;
}

class TestSession final : public QObject
{
    Q_OBJECT

private slots:
    void applyRebuildsPanels()
    {
        AppSession session(defaultConfig(), QString());
        const std::size_t all = session.window().panels().size();
        QVERIFY(all > 2);
        session.apply(onlyKinds({PanelKind::Cpu, PanelKind::Uptime}));
        QCOMPARE(session.window().panels().size(), std::size_t{2});
        QVERIFY(!session.config().panel(PanelKind::Mem).enabled);
        session.apply(defaultConfig());
        QCOMPARE(session.window().panels().size(), all);
    }

    void applyKeepsHistory()
    {
        AppSession session(onlyKinds({PanelKind::Cpu}), QString());
        for (int i = 0; i < 3; ++i) {
            session.sampler().tick();
        }
        const auto busy = session.registry().find("cpu.busy");
        QVERIFY(busy);
        const std::size_t before = session.registry().history(*busy).size();
        QVERIFY(before >= 2);
        session.apply(onlyKinds({PanelKind::Cpu}));
        QCOMPARE(session.registry().find("cpu.busy"), busy);
        QCOMPARE(session.registry().history(*busy).size(), before);
    }

    void applyKeepsPluginRows()
    {
        if (!QK_HAVE_PLUGINS) {
            QSKIP("plugins not built (QKRELLM_BUILD_PLUGINS=OFF)");
        }
        Config c = onlyKinds({PanelKind::Cpu});
        c.plugins = {{.name = "example-hello", .after = PanelKind::Cpu}};
        AppSession session(c, QString());
        QCOMPARE(session.window().panels().back()->label(), QStringLiteral("Hello"));
        session.sampler().tick();
        session.sampler().tick();
        const auto hello = session.registry().find("plugin.example-hello.count");
        QVERIFY(hello);
        QCOMPARE(session.registry().history(*hello).size(), std::size_t{2});
        session.apply(c);
        QCOMPARE(session.window().panels().back()->label(), QStringLiteral("Hello"));
        QCOMPARE(session.registry().find("plugin.example-hello.count"), hello);
        session.sampler().tick();
        QCOMPARE(session.registry().history(*hello).size(), std::size_t{3}); // history kept
    }

    void applyKeepsUnchangedPluginInstance()
    {
        if (!QK_HAVE_PLUGINS) {
            QSKIP("plugins not built (QKRELLM_BUILD_PLUGINS=OFF)");
        }
        Config c = onlyKinds({PanelKind::Cpu});
        c.plugins = {{.name = "example-hello", .after = PanelKind::Cpu}};
        AppSession session(c, QString());
        QCOMPARE(session.plugins().creations(), std::size_t{1});
        const auto hello = session.registry().find("plugin.example-hello.count");
        QVERIFY(hello);
        session.sampler().tick();
        session.sampler().tick(); // counted 1, 2

        c.theme = "light"; // not the plugin's business: same instance, it keeps counting
        session.apply(c);
        QCOMPARE(session.plugins().creations(), std::size_t{1});
        session.sampler().tick();
        QCOMPARE(session.registry().history(*hello).latest(), 3.0F);

        c.pluginSettings["example-hello"] = {{"step", "2"}}; // its options: a new instance
        session.apply(c);
        QCOMPARE(session.plugins().creations(), std::size_t{2});
        session.sampler().tick();
        QCOMPARE(session.registry().history(*hello).latest(), 2.0F);
        QCOMPARE(session.registry().history(*hello).size(), std::size_t{4}); // history kept

        c.plugins.clear(); // disabled: destroyed
        session.apply(c);
        QCOMPARE(session.plugins().size(), std::size_t{0});
    }

    void applyReorderKeepsInstance()
    {
        if (!QK_HAVE_PLUGINS) {
            QSKIP("plugins not built (QKRELLM_BUILD_PLUGINS=OFF)");
        }
        Config c = onlyKinds({PanelKind::Cpu, PanelKind::Uptime});
        c.plugins = {{.name = "example-hello", .after = PanelKind::Cpu}};
        AppSession session(c, QString());
        QVERIFY(session.window().panels().back()->label() != QStringLiteral("Hello"));
        c.plugins = {{.name = "example-hello", .after = PanelKind::Uptime}};
        session.apply(c);
        QCOMPARE(session.plugins().creations(), std::size_t{1});
        QCOMPARE(session.window().panels().back()->label(), QStringLiteral("Hello"));
    }

    void applyManyTimesDoesNotGrow()
    {
        if constexpr (!qk::test::AllocProbe::kAvailable) {
            QSKIP("allocation probe needs glibc and no AddressSanitizer");
        }
        AppSession session(defaultConfig(), QString());
        session.apply(defaultConfig());
        const std::size_t panels = session.window().panels().size();
        const std::size_t metrics = session.registry().size();
        for (int i = 0; i < 10; ++i) {
            session.apply(defaultConfig());
        }
        QCOMPARE(session.window().panels().size(), panels);
        QCOMPARE(session.registry().size(), metrics);
        for (int i = 0; i < 2; ++i) { // warm-up after the rebuild
            session.sampler().tick();
            session.window().refresh();
        }
        qk::test::AllocProbe::start();
        for (int i = 0; i < 10; ++i) {
            session.sampler().tick();
            session.window().refresh();
        }
        QCOMPARE(qk::test::AllocProbe::stop().calls, 0L);
    }

    void windowOptionsAtRuntime()
    {
        AppSession session(defaultConfig(), QString());
        session.window().move(50, 60);
        session.window().show();
        QVERIFY(QTest::qWaitForWindowExposed(&session.window()));
        const QPoint before = session.window().pos();
        Config c = defaultConfig();
        c.window.decorations = false;
        c.window.alwaysOnTop = true;
        session.apply(c);
        QVERIFY(session.window().isVisible());
        QCOMPARE(session.window().pos(), before);
        QVERIFY(session.window().windowFlags().testFlag(Qt::FramelessWindowHint));
        QVERIFY(session.window().windowFlags().testFlag(Qt::WindowStaysOnTopHint));
        QVERIFY(session.window().testAttribute(Qt::WA_QuitOnClose));
    }

    void trayAtRuntime()
    {
        AppSession session(defaultConfig(), QString());
        QVERIFY(session.tray() == nullptr);
        Config c = defaultConfig();
        c.window.trayIcon = true;
        session.apply(c);
        QVERIFY(session.tray() != nullptr);
        session.apply(defaultConfig());
        QVERIFY(session.tray() == nullptr);
    }

    void menuHasPreferences()
    {
        AppSession session(defaultConfig(), QString());
        QAction* prefs = actionNamed(session.window(), QStringLiteral("Preferences"));
        QVERIFY(prefs != nullptr);
        QVERIFY(actionNamed(session.window(), QStringLiteral("Quit")) != nullptr);
        QSignalSpy spy(&session, &AppSession::preferencesRequested);
        prefs->trigger();
        QCOMPARE(spy.count(), 1);
    }

    void preferencesSingleInstance()
    {
        AppSession session(defaultConfig(), QString());
        session.openPreferences();
        const qk::ui::PreferencesDialog* first = session.preferences();
        QVERIFY(first != nullptr);
        session.openPreferences();
        QCOMPARE(session.preferences(), first);
    }

    void applySavesAndRebuilds()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("sub/qkrellm.conf")); // dir not there yet
        AppSession session(defaultConfig(), path);
        QVERIFY(session.applyAndSave(onlyKinds({PanelKind::Cpu})));
        QCOMPARE(session.window().panels().size(), std::size_t{1});
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray text = f.readAll();
        QVERIFY(text.contains("configVersion=2"));
        const QSettings saved(path, QSettings::IniFormat);
        const Config reloaded = qk::core::loadConfig(saved).config;
        QVERIFY(reloaded.panel(PanelKind::Cpu).enabled);
        QVERIFY(!reloaded.panel(PanelKind::Mem).enabled);
    }

    void applyRefusesUnparsable()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("qkrellm.conf"));
        const QByteArray text = "[swap\nenabled=false\n";
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(text);
        }
        AppSession session(defaultConfig(), path);
        const std::size_t panels = session.window().panels().size();
        QString error;
        session.setErrorHandler([&error](const QString& message) { error = message; });
        QVERIFY(!session.applyAndSave(onlyKinds({PanelKind::Cpu})));
        QVERIFY2(error.contains(QStringLiteral("syntax")), qPrintable(error));
        QCOMPARE(session.window().panels().size(), panels); // layout untouched
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), text);
    }

    void applyRefusesNewerVersion()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("qkrellm.conf"));
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("[General]\nconfigVersion=99\n");
        }
        AppSession session(defaultConfig(), path);
        QString error;
        session.setErrorHandler([&error](const QString& message) { error = message; });
        QVERIFY(!session.applyAndSave(defaultConfig()));
        QVERIFY2(error.contains(QStringLiteral("newer")), qPrintable(error));
    }

    void closingPreferencesKeepsRunningWhenHidden()
    {
        // Window hidden from the tray, Preferences opened from the tray menu and closed:
        // it is the last visible window, but closing it must not quit qkrellm.
        AppSession session(defaultConfig(), QString());
        session.window().show();
        QVERIFY(QTest::qWaitForWindowExposed(&session.window()));
        session.window().hide();
        session.openPreferences();
        // Qt quits when the last window with WA_QuitOnClose closes (QDialog::done() closes).
        QVERIFY(!session.preferences()->testAttribute(Qt::WA_QuitOnClose));
        QSignalSpy lastClosed(qApp, &QGuiApplication::lastWindowClosed);
        session.preferences()->reject();
        QCoreApplication::processEvents();
        QCOMPARE(lastClosed.count(), 0);
    }

    void showWindowBringsBackAHiddenOne()
    {
        // What a second launch asks of the running instance.
        AppSession session(defaultConfig(), QString());
        session.window().show();
        QVERIFY(QTest::qWaitForWindowExposed(&session.window()));
        session.window().hide(); // from the tray
        session.showWindow();
        QVERIFY(session.window().isVisible());
        session.window().showMinimized();
        session.showWindow();
        QVERIFY(!session.window().isMinimized());
    }

    void aboutShowsVersions()
    {
        AppSession session(defaultConfig(), QString());
        session.window().show();
        QVERIFY(QTest::qWaitForWindowExposed(&session.window()));
        const auto actions = session.window().actions();
        const auto about = std::ranges::find_if(actions, [](const QAction* a) {
            return a->text() == QStringLiteral("About qkrellm\u2026");
        });
        QVERIFY(about != actions.end());
        QVERIFY(session.about() == nullptr); // built only when asked
        (*about)->trigger();
        QPointer<qk::ui::AboutDialog> dialog = session.about();
        QVERIFY(dialog);
        QVERIFY(dialog->isVisible());
        const auto* version = dialog->findChild<QLabel*>(QStringLiteral("version"));
        const auto* details = dialog->findChild<QLabel*>(QStringLiteral("details"));
        QVERIFY(version && details);
        QVERIFY(version->text().contains(qk::core::versionString()));
        QVERIFY(details->text().contains(QString::fromLatin1(qVersion())));
        QVERIFY(details->text().contains(QStringLiteral("Plugin ABI 1.0")));
        QVERIFY(details->text().contains(QStringLiteral("GPL-3.0-or-later")));
        QVERIFY(details->text().contains(QStringLiteral("https://github.com/ferion11/qkrellm")));
        (*about)->trigger(); // one dialog at a time
        QCOMPARE(session.about(), dialog.data());
        // Closing it, even as the last visible window, must not quit qkrellm.
        session.window().hide();
        QVERIFY(!dialog->testAttribute(Qt::WA_QuitOnClose));
        QSignalSpy lastClosed(qApp, &QGuiApplication::lastWindowClosed);
        dialog->reject();
        QCoreApplication::processEvents();
        QCOMPARE(lastClosed.count(), 0);
    }

    void removingTrayShowsHiddenWindow()
    {
        Config withTray = defaultConfig();
        withTray.window.trayIcon = true;
        AppSession session(withTray, QString());
        session.window().show();
        QVERIFY(QTest::qWaitForWindowExposed(&session.window()));
        session.window().hide();        // hidden from the tray
        session.apply(defaultConfig()); // tray off: the window is the only way back
        QVERIFY(session.window().isVisible());
    }

    void cancelLeavesFileAndPanels()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("qkrellm.conf"));
        AppSession session(onlyKinds({PanelKind::Cpu, PanelKind::Mem}), path);
        QVERIFY(session.applyAndSave(onlyKinds({PanelKind::Cpu, PanelKind::Mem})));
        QFile before(path);
        QVERIFY(before.open(QIODevice::ReadOnly));
        const QByteArray text = before.readAll();
        before.close();
        const std::size_t panels = session.window().panels().size();
        const QColor background = session.window().theme().windowBackground;

        session.openPreferences();
        auto* theme = session.preferences()->findChild<QComboBox*>(QStringLiteral("theme"));
        QVERIFY(theme != nullptr);
        theme->setCurrentIndex(theme->findData(QStringLiteral("light")));
        auto* buttons =
            session.preferences()->findChild<QDialogButtonBox*>(QStringLiteral("buttons"));
        buttons->button(QDialogButtonBox::Cancel)->click();
        QCoreApplication::processEvents();

        QVERIFY(session.preferences() == nullptr || !session.preferences()->isVisible());
        QFile after(path);
        QVERIFY(after.open(QIODevice::ReadOnly));
        QCOMPARE(after.readAll(), text);
        QCOMPARE(session.window().panels().size(), panels);
        QCOMPARE(session.window().theme().windowBackground, background);
    }

    void okKeepsDialogOpenWhenSaveFails()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("qkrellm.conf"));
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("[swap\n");
        }
        AppSession session(defaultConfig(), path);
        session.setErrorHandler([](const QString&) {});
        session.openPreferences();
        auto* buttons =
            session.preferences()->findChild<QDialogButtonBox*>(QStringLiteral("buttons"));
        buttons->button(QDialogButtonBox::Ok)->click();
        QCoreApplication::processEvents();
        QVERIFY(session.preferences() != nullptr && session.preferences()->isVisible());

        QFile::remove(path); // now it can be written: OK closes
        buttons->button(QDialogButtonBox::Ok)->click();
        QCoreApplication::processEvents();
        QVERIFY(session.preferences() == nullptr || !session.preferences()->isVisible());
    }

    void applyThemeResizes()
    {
        QTemporaryDir data;
        QVERIFY(QDir(data.path()).mkpath(QStringLiteral("qkrellm/themes/wide")));
        {
            QFile f(data.filePath(QStringLiteral("qkrellm/themes/wide/theme.ini")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("[Sizes]\npanelWidth=120\nchartHeight=20\n");
        }
        const QByteArray saved = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", data.path().toLocal8Bit());
        const auto restore = qScopeGuard([&saved] { // also when a check below fails
            if (saved.isNull()) {
                qunsetenv("XDG_DATA_HOME");
            } else {
                qputenv("XDG_DATA_HOME", saved);
            }
        });
        AppSession session(onlyKinds({PanelKind::Cpu}), QString());
        QVERIFY(session.window().sizeHint().width() < 120);
        Config c = onlyKinds({PanelKind::Cpu});
        c.theme = "wide";
        session.apply(c);
        QVERIFY(session.window().sizeHint().width() >= 120);
        QCOMPARE(session.window().theme().panelWidth, 120);
        QCOMPARE(session.window().panels().front()->chart()->sizeHint().height(), 20);
    }

    void applyFontRoundTrip()
    {
        AppSession session(onlyKinds({PanelKind::Cpu}), QString());
        QVERIFY(dynamic_cast<const qk::ui::BitmapTextRenderer*>(&session.window().textRenderer()));
        Config c = onlyKinds({PanelKind::Cpu});
        c.font = qk::core::FontKind::System;
        c.fontSize = 12;
        session.apply(c);
        QVERIFY(
            dynamic_cast<const qk::ui::SystemFontTextRenderer*>(&session.window().textRenderer()));
        session.apply(onlyKinds({PanelKind::Cpu}));
        QVERIFY(dynamic_cast<const qk::ui::BitmapTextRenderer*>(&session.window().textRenderer()));
        QCOMPARE(session.window().panels().size(), std::size_t{1});
    }
};

} // namespace

QTEST_MAIN(TestSession)
#include "tst_session.moc"
