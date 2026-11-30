// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/layout.h"
#include "core/config.h"
#include "core/metricregistry.h"
#include "core/sampler.h"
#include "ui/chartwidget.h"
#include "ui/mainwindow.h"
#include "ui/panel.h"

#include <QObject>
#include <QTest>

#include <algorithm>
#include <chrono>
#include <vector>

using qk::app::buildLayout;
using qk::core::Config;
using qk::core::defaultConfig;
using qk::core::MetricRegistry;
using qk::core::PanelKind;
using qk::core::Sampler;
using qk::ui::MainWindow;

namespace {

/// Only `kinds` enabled, placed first in that order (real /proc and /sys underneath).
Config onlyKinds(const std::vector<PanelKind>& kinds)
{
    Config c = defaultConfig();
    for (auto& p : c.panels) {
        p.enabled = false;
    }
    std::vector<PanelKind> order = kinds;
    for (const PanelKind k : c.order) {
        if (std::ranges::find(order, k) == order.end()) {
            order.push_back(k);
        }
    }
    c.order = order;
    for (const PanelKind k : kinds) {
        c.panel(k).enabled = true;
    }
    return c;
}

class TestLayout final : public QObject
{
    Q_OBJECT

private slots:
    void followsConfiguredOrder()
    {
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        const std::vector<PanelKind> kinds{
            PanelKind::Uptime, PanelKind::Mem, PanelKind::Cpu, PanelKind::Clock, PanelKind::Load,
        };
        const auto result = buildLayout(onlyKinds(kinds), registry, sampler, window);
        QCOMPARE(result.built, kinds);
        QCOMPARE(result.panelCount, std::size_t{5});
    }

    void disabledKindsBuildNothing()
    {
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        const auto result = buildLayout(onlyKinds({}), registry, sampler, window);
        QVERIFY(result.built.empty());
        QCOMPARE(result.panelCount, std::size_t{0});
    }

    void defaultsAreTodaysStack()
    {
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        const Config config = defaultConfig();
        const auto result = buildLayout(config, registry, sampler, window);
        QVERIFY(result.built.size() >= 2);
        QCOMPARE(result.built[0], PanelKind::Clock);
        QCOMPARE(result.built[1], PanelKind::Cpu);
        QVERIFY(std::ranges::find(result.built, PanelKind::Wifi) == result.built.end());
        // A subsequence of the configured order.
        auto it = config.order.begin();
        for (const PanelKind k : result.built) {
            it = std::find(it, config.order.end(), k);
            QVERIFY(it != config.order.end());
        }
        QVERIFY(result.panelCount >= result.built.size());
    }

    void memOptions()
    {
        {
            MetricRegistry registry(256);
            Sampler sampler(std::chrono::milliseconds(1000));
            MainWindow window(registry);
            Config c = onlyKinds({PanelKind::Mem});
            c.panel(PanelKind::Mem).chart = false;
            c.panel(PanelKind::Mem).showTotal = false;
            QCOMPARE(buildLayout(c, registry, sampler, window).panelCount, std::size_t{1});
            QVERIFY(window.panels().front()->chart() == nullptr);
            QVERIFY(!window.panels().front()->showsTotal());
        }
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c = onlyKinds({PanelKind::Mem});
        c.panel(PanelKind::Mem).chartHeight = 12;
        QCOMPARE(buildLayout(c, registry, sampler, window).panelCount, std::size_t{1});
        QVERIFY(window.panels().front()->showsTotal());
        QCOMPARE(window.panels().front()->chart()->sizeHint().height(), 12);
    }

    void diskWithoutChart()
    {
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c = onlyKinds({PanelKind::Disk});
        c.panel(PanelKind::Disk).chart = false;
        buildLayout(c, registry, sampler, window);
        for (const auto* panel : window.panels()) { // none on a machine without disks
            QVERIFY(panel->chart() == nullptr);
        }
    }

    void unusedMonitorsAreNotCreated()
    {
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        const auto result = buildLayout(onlyKinds({PanelKind::Clock}), registry, sampler, window);
        QCOMPARE(result.panelCount, std::size_t{1});
        QCOMPARE(registry.size(), std::size_t{0}); // monitors register metrics when constructed
    }
};

} // namespace

QTEST_MAIN(TestLayout)
#include "tst_layout.moc"
