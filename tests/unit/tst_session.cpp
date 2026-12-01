// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocprobe.h"
#include "app/session.h"
#include "core/config.h"
#include "core/metricregistry.h"
#include "core/sampler.h"
#include "ui/mainwindow.h"

#include <QAction>
#include <QObject>
#include <QSignalSpy>
#include <QSystemTrayIcon>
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
};

} // namespace

QTEST_MAIN(TestSession)
#include "tst_session.moc"
