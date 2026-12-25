// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocprobe.h"
#include "app/layout.h"
#include "core/config.h"
#include "core/metricregistry.h"
#include "core/sampler.h"
#include "pluginhost/plugininstances.h"
#include "ui/chartwidget.h"
#include "ui/mainwindow.h"
#include "ui/panel.h"

#include <QFile>
#include <QImage>
#include <QObject>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTest>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <vector>

using qk::app::buildLayout;
using qk::core::Config;
using qk::core::defaultConfig;
using qk::core::MetricRegistry;
using qk::core::PanelKind;
using qk::core::Sampler;
using qk::ui::MainWindow;

#ifndef QK_HAVE_CPUFREQ
#define QK_HAVE_CPUFREQ 0 // set by tests/unit/CMakeLists.txt with the plugins
#endif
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
        QCOMPARE(result.built[0], PanelKind::Host);
        QCOMPARE(result.built[1], PanelKind::Clock);
        QCOMPARE(result.built[2], PanelKind::Cpu);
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

    void perCpuCharts()
    {
        QFile stat(QStringLiteral("/proc/stat"));
        QVERIFY(stat.open(QIODevice::ReadOnly));
        std::size_t cpus = 0;
        for (const QByteArray& line : stat.readAll().split('\n')) {
            if (line.size() > 3 && line.startsWith("cpu") &&
                std::isdigit(static_cast<unsigned char>(line[3])) != 0) {
                ++cpus;
            }
        }
        QVERIFY(cpus > 0);
        for (const bool aggregate : {false, true}) {
            MetricRegistry registry(256);
            Sampler sampler(std::chrono::milliseconds(1000));
            MainWindow window(registry);
            Config c = onlyKinds({PanelKind::Cpu});
            c.panel(PanelKind::Cpu).aggregate = aggregate;
            c.panel(PanelKind::Cpu).perCpu = true;
            c.panel(PanelKind::Cpu).chartHeight = 10;
            const auto result = buildLayout(c, registry, sampler, window);
            QCOMPARE(result.panelCount, cpus + (aggregate ? 1 : 0));
            for (const auto* panel : window.panels()) {
                QCOMPARE(panel->chart()->sizeHint().height(), 10);
            }
        }
    }

    void perCpuOffRegistersNoPerCpuMetrics()
    {
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c = onlyKinds({PanelKind::Cpu});
        c.panel(PanelKind::Cpu).perCpu = false;
        QCOMPARE(buildLayout(c, registry, sampler, window).panelCount, std::size_t{1});
        QVERIFY(!registry.find("cpu0.busy"));
    }

    void perCpuToggledOnByApply()
    {
        // Off, then on (Apply rebuilds with the same registry): the per-CPU charts appear and
        // are sampled.
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c = onlyKinds({PanelKind::Cpu});
        c.panel(PanelKind::Cpu).aggregate = false;
        c.panel(PanelKind::Cpu).perCpu = false;
        QCOMPARE(buildLayout(c, registry, sampler, window).panelCount, std::size_t{0});
        sampler.clearMonitors();
        c.panel(PanelKind::Cpu).perCpu = true;
        const auto result = buildLayout(c, registry, sampler, window);
        QVERIFY(result.panelCount > 0);
        const auto handle = registry.find("cpu0.busy");
        QVERIFY(handle);
        sampler.tick();
        QVERIFY(!registry.history(*handle).empty());
    }

    void sensorOptions()
    {
        {
            MetricRegistry registry(256);
            Sampler sampler(std::chrono::milliseconds(1000));
            MainWindow window(registry);
            Config c = onlyKinds({PanelKind::Sensors});
            c.panel(PanelKind::Sensors).chart = false;
            buildLayout(c, registry, sampler, window);
            for (const auto* panel : window.panels()) {
                QVERIFY(panel->chart() == nullptr);
            }
        }
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c = onlyKinds({PanelKind::Sensors});
        c.panel(PanelKind::Sensors).devices = {"missing.hwmon99.temp1"};
        // A typo and a driver not loaded yet look alike: say so once, at startup.
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral(
                                 "sensors/show: 'missing\\.hwmon99\\.temp1' not present")));
        QCOMPARE(buildLayout(c, registry, sampler, window).panelCount, std::size_t{1});
    }

    void wifiRows()
    {
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c = defaultConfig();
        c.order = {PanelKind::Wifi};
        c.panel(PanelKind::Wifi).enabled = true;
        c.panel(PanelKind::Wifi).devices = {"wlan0", "wlan9"};
        c.panel(PanelKind::Wifi).labels = {"wifi", ""};
        auto result = buildLayout(c, registry, sampler, window);
        QCOMPARE(result.built, std::vector<PanelKind>{PanelKind::Wifi});
        QCOMPARE(result.panelCount, std::size_t{2});
        QVERIFY(registry.find("wifi.wlan0.level"));
        QVERIFY(registry.find("wifi.wlan9.level"));
        // A percentage by default, dBm on request.
        QCOMPARE(window.panels().front()->valueFormat(), qk::ui::ValueFormat::SignalPercent);

        // Automatic: a single row, whatever the machine has.
        MetricRegistry registry2(256);
        Sampler sampler2(std::chrono::milliseconds(1000));
        MainWindow window2(registry2);
        c.panel(PanelKind::Wifi).devices.clear();
        c.panel(PanelKind::Wifi).labels.clear();
        c.panel(PanelKind::Wifi).percent = false;
        result = buildLayout(c, registry2, sampler2, window2);
        QCOMPARE(result.panelCount, std::size_t{1});
        QVERIFY(registry2.find("wifi.level"));
        QCOMPARE(window2.panels().front()->valueFormat(), qk::ui::ValueFormat::Dbm);
    }

    void pluginRows()
    {
        if (!QK_HAVE_PLUGINS) {
            QSKIP("plugins not built (QKRELLM_BUILD_PLUGINS=OFF)");
        }
        qk::pluginhost::PluginInstances loader;
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c = defaultConfig();
        c.plugins = {{.name = "example-hello", .after = PanelKind::Host}};
        const auto result = buildLayout(c, registry, sampler, window, &loader);
        QCOMPARE(result.plugins, std::vector<std::string>{"example-hello"});
        QVERIFY(window.panels().size() >= 3);
        QCOMPARE(window.panels()[1]->label(), QStringLiteral("Hello")); // right after host
        QCOMPARE(window.panels()[1]->valueFormat(), qk::ui::ValueFormat::Number);
        sampler.tick();
        QCOMPARE(registry.history(*registry.find("plugin.example-hello.count")).latest(), 1.0F);

        // At the top (after = nullopt) and after a disabled kind (still placed).
        MetricRegistry registry2(256);
        Sampler sampler2(std::chrono::milliseconds(1000));
        MainWindow window2(registry2);
        qk::pluginhost::PluginInstances loader2; // instances belong to one registry
        c.plugins = {{.name = "example-hello", .after = std::nullopt}};
        buildLayout(c, registry2, sampler2, window2, &loader2);
        QCOMPARE(window2.panels()[0]->label(), QStringLiteral("Hello"));
    }

    void pluginTextAndImageRows()
    {
        if (!QK_HAVE_PLUGINS) {
            QSKIP("plugins not built (QKRELLM_BUILD_PLUGINS=OFF)");
        }
        qk::pluginhost::PluginInstances plugins;
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c = onlyKinds({});
        c.plugins = {{.name = "text-image", .after = std::nullopt}};
        c.pluginSettings["text-image"] = {{"mode", "0"}};
        buildLayout(c, registry, sampler, window, &plugins);
        QCOMPARE(window.panels().size(), std::size_t{3}); // text, picture, count
        const int pad = window.theme().panelPadding;
        QCOMPARE(window.panels()[1]->sizeHint().height(), 16 + (2 * pad));
        sampler.tick();
        window.refresh();
        // The text row shows the plugin's text: its header differs from a fresh one.
        auto* text = window.panels()[0];
        text->resize(text->sizeHint());
        const QImage withText = text->grab().toImage();
        MetricRegistry registry2(256);
        Sampler sampler2(std::chrono::milliseconds(1000));
        MainWindow window2(registry2);
        qk::pluginhost::PluginInstances plugins2;
        buildLayout(c, registry2, sampler2, window2, &plugins2); // not sampled: no text yet
        auto* empty = window2.panels()[0];
        empty->resize(empty->sizeHint());
        QVERIFY(withText != empty->grab().toImage());
    }

    void pluginChartHeight()
    {
        if (!QK_HAVE_CPUFREQ) { // 0 too without QKRELLM_BUILD_PLUGINS
            QSKIP("cpufreq not built (QKRELLM_BUILD_PLUGINS or QKRELLM_PLUGIN_CPUFREQ=OFF)");
        }
        qk::pluginhost::PluginInstances loader;
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c = defaultConfig();
        c.plugins = {{.name = "cpufreq", .after = std::nullopt}};
        c.pluginSettings["cpufreq"] = {{"chartHeight", "12"}};
        buildLayout(c, registry, sampler, window, &loader);
        QVERIFY(window.panels().front()->chart() != nullptr);
        QCOMPARE(window.panels().front()->chart()->sizeHint().height(), 12);
    }

    void defaultConfigLoadsNoPlugin()
    {
        QTest::failOnWarning(QRegularExpression(QStringLiteral("plugin")));
        qk::pluginhost::PluginInstances loader;
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        const auto result = buildLayout(defaultConfig(), registry, sampler, window, &loader);
        QVERIFY(result.plugins.empty());
        QCOMPARE(loader.loader().lookups(), std::size_t{0}); // nothing looked for, nothing loaded
        QVERIFY(!registry.find("plugin.example-hello.count"));
    }

    void configBuiltLayoutDoesNotAllocate()
    {
        if constexpr (!qk::test::AllocProbe::kAvailable) {
            QSKIP("allocation probe needs glibc and no AddressSanitizer");
        }
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry); // hidden: measures our refresh code, not Qt's painting
        qk::pluginhost::PluginInstances loader;
        Config c = defaultConfig();
        if (QK_HAVE_PLUGINS) {
            c.plugins = {{.name = "example-hello", .after = PanelKind::Cpu}};
        }
        auto& cpu = c.panel(PanelKind::Cpu);
        cpu.perCpu = true;
        cpu.chartHeight = 10;
        c.panel(PanelKind::Sensors).devices = {
            "acpitz.thermal_zone0.temp1",
            "missing.hwmon99.temp1",
        };
        c.panel(PanelKind::Fs).devices = {"/", "/nonexistent-qk"};
        c.panel(PanelKind::Net).devices = {"lo", "nonexistent0"};
        c.panel(PanelKind::Wifi).enabled = true;
        c.panel(PanelKind::Wifi).devices = {"wlan0", "nonexistent0"};
        c.panel(PanelKind::Mem).chart = false;
        c.panel(PanelKind::Mem).showTotal = false;
        c.dateFormat = "ddd d MMM";
        c.timeFormat = "h:mm:ss AP";
        buildLayout(c, registry, sampler, window, &loader);
        // Warm-up: the first ticks open files lazily and run the missing-sensor rediscovery
        // (hwmon tick 0); the next one is at tick kRetryTicks (30), outside the window.
        for (int i = 0; i < 2; ++i) {
            sampler.tick();
            window.refresh();
        }
        qk::test::AllocProbe::start();
        for (int i = 0; i < 20; ++i) {
            sampler.tick();
            window.refresh();
        }
        QCOMPARE(qk::test::AllocProbe::stop().calls, 0L);
        // Control: the probe does count in this binary (here, inside QtCore).
        qk::test::AllocProbe::start();
        const QByteArray control(100, 'x');
        QVERIFY(qk::test::AllocProbe::stop().calls >= 1);
    }

    void labelsReplaceDefaults()
    {
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c =
            onlyKinds({PanelKind::Mem, PanelKind::Fs, PanelKind::Sensors, PanelKind::Uptime});
        c.panel(PanelKind::Mem).label = "RAM";
        c.panel(PanelKind::Fs).devices = {"/", "/proc"};
        c.panel(PanelKind::Fs).labels = {"root", ""};
        c.panel(PanelKind::Sensors).devices = {"missing.hwmon99.temp1"};
        c.panel(PanelKind::Sensors).labels = {"E-core"};
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("not present")));
        buildLayout(c, registry, sampler, window);
        const auto& p = window.panels();
        QCOMPARE(p.size(), std::size_t{5});
        QCOMPARE(p[0]->label(), QStringLiteral("RAM"));
        QCOMPARE(p[1]->label(), QStringLiteral("root"));
        QCOMPARE(p[2]->label(), QStringLiteral("/proc")); // no label: the default
        QCOMPARE(p[3]->label(), QStringLiteral("E-core"));
        QCOMPARE(p[4]->label(), QStringLiteral("Up"));
    }

    void hostPanelShowsHostName()
    {
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c = onlyKinds({PanelKind::Host});
        buildLayout(c, registry, sampler, window);
        QCOMPARE(window.panels().size(), std::size_t{1});
        QCOMPARE(window.panels().front()->label(), QSysInfo::machineHostName());
        QVERIFY(!window.panels().front()->label().isEmpty());
        QCOMPARE(registry.size(), std::size_t{0}); // no monitor: a fixed label
    }

    void fsBytesOrPercent()
    {
        for (const bool bytes : {false, true}) {
            MetricRegistry registry(256);
            Sampler sampler(std::chrono::milliseconds(1000));
            MainWindow window(registry);
            Config c = onlyKinds({PanelKind::Fs});
            c.panel(PanelKind::Fs).devices = {"/"};
            c.panel(PanelKind::Fs).showBytes = bytes;
            buildLayout(c, registry, sampler, window);
            QCOMPARE(window.panels().size(), std::size_t{1});
            const auto* panel = window.panels().front();
            QCOMPARE(panel->valueFormat(),
                     bytes ? qk::ui::ValueFormat::Bytes : qk::ui::ValueFormat::Percent);
            QCOMPARE(panel->showsTotal(), bytes); // "used/total" like the memory row
        }
    }

    void eachKindOnce()
    {
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        MainWindow window(registry);
        Config c = onlyKinds({PanelKind::Uptime, PanelKind::Cpu});
        c.order.insert(c.order.begin(), PanelKind::Uptime); // a hand-built Config, not loaded
        const auto result = buildLayout(c, registry, sampler, window);
        QCOMPARE(std::ranges::count(result.built, PanelKind::Uptime), 1);
        QCOMPARE(result.panelCount, std::size_t{2});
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
