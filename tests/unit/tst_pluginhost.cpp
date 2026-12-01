// SPDX-License-Identifier: GPL-3.0-or-later
// The plugin host against real .so files: the example plugin and the misbehaving ones of
// tests/unit/plugins (QKRELLM_PLUGIN_PATH points at both build directories).
#include "allocprobe.h"
#include "core/metricregistry.h"
#include "pluginhost/pluginloader.h"
#include "pluginhost/pluginmonitor.h"

#include <QObject>
#include <QRegularExpression>
#include <QTest>

#include <chrono>
#include <cmath>

using qk::core::MetricRegistry;
using qk::pluginhost::PluginLoader;
using qk::pluginhost::PluginMonitor;

namespace {

constexpr std::chrono::milliseconds kTick{1000};

float latest(const MetricRegistry& registry, qk::core::MetricHandle h)
{
    return registry.history(h).latest();
}

class TestPluginHost final : public QObject
{
    Q_OBJECT

private slots:
    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral(".*"))); }

    void loadsExample()
    {
        PluginLoader loader;
        const auto plugin = loader.load("example-hello");
        QVERIFY(plugin != nullptr);
        QCOMPARE(plugin->name, std::string("example-hello"));
        QVERIFY(!plugin->dir.empty());
        QCOMPARE(loader.load("example-hello").get(), plugin.get()); // cached
        MetricRegistry registry(8);
        QTest::ignoreMessage(QtInfoMsg, "qkrellm: plugin 'example-hello': example-hello: created");
        const auto monitor = PluginMonitor::create(plugin, registry, kTick);
        QVERIFY(monitor);
        QCOMPARE(monitor->rows().size(), std::size_t{1});
        QCOMPARE(monitor->rows()[0].label, std::string("Hello"));
        QCOMPARE(monitor->rows()[0].format, std::uint32_t{QK_FORMAT_NUMBER});
        QVERIFY(!monitor->rows()[0].chart);
        QCOMPARE(registry.info(monitor->rows()[0].metric).id,
                 std::string("plugin.example-hello.0"));
        monitor->sample();
        monitor->sample();
        QCOMPARE(registry.history(monitor->rows()[0].metric).size(), std::size_t{2});
        QCOMPARE(latest(registry, monitor->rows()[0].metric), 2.0F);
        QCOMPARE(monitor->periodTicks(), 1);
    }

    void rejectsInvalidPlugins_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("message");
        QTest::newRow("version") << "bad-version" << "another plugin ABI version";
        QTest::newRow("entry") << "no-entry" << "does not export qk_plugin_entry";
        QTest::newRow("sample") << "null-sample" << "without create, sample or destroy";
        QTest::newRow("missing") << "nonexistent" << "not found";
        QTest::newRow("name") << "../plugins/example-hello" << "invalid plugin name";
    }

    void rejectsInvalidPlugins()
    {
        QFETCH(QString, name);
        QFETCH(QString, message);
        PluginLoader loader;
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("^qkrellm: plugin '%1': .*%2")
                                                    .arg(QRegularExpression::escape(name),
                                                         QRegularExpression::escape(message))));
        QVERIFY(loader.load(name.toStdString()) == nullptr);
        QVERIFY(loader.load(name.toStdString()) == nullptr); // reported once
    }

    void createFailuresDropThePlugin()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        for (const char* name : {"create-fails", "no-rows"}) {
            const auto plugin = loader.load(name);
            QVERIFY(plugin != nullptr);
            QTest::ignoreMessage(
                QtWarningMsg,
                QRegularExpression(QStringLiteral("^qkrellm: plugin '%1': (create\\(\\) failed|"
                                                  "declares no rows)")
                                       .arg(QLatin1StringView(name))));
            QVERIFY(PluginMonitor::create(plugin, registry, kTick) == nullptr);
        }
    }

    void errorsGiveNaNAndOneWarning()
    {
        PluginLoader loader;
        const auto plugin = loader.load("errors");
        QVERIFY(plugin != nullptr);
        MetricRegistry registry(64);
        const auto monitor = PluginMonitor::create(plugin, registry, kTick);
        QVERIFY(monitor);
        QCOMPARE(monitor->periodTicks(), 3); // 2500 ms at 1 s, rounded
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'errors': push() outside sample() or to an "
                             "unknown row ignored");
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'errors': sample() failed 10 times in a row");
        for (int i = 0; i < 12; ++i) {
            monitor->sample();
        }
        const auto& history = registry.history(monitor->rows()[0].metric);
        QCOMPARE(history.size(), std::size_t{12});
        QVERIFY(std::isnan(history.latest()));
    }

    void periodOfOneTickAtLeast()
    {
        PluginLoader loader;
        const auto plugin = loader.load("example-hello");
        QVERIFY(plugin != nullptr);
        MetricRegistry registry(8);
        QTest::ignoreMessage(QtInfoMsg, "qkrellm: plugin 'example-hello': example-hello: created");
        const auto fast = PluginMonitor::create(plugin, registry, std::chrono::seconds(5));
        QVERIFY(fast);
        QCOMPARE(fast->periodTicks(), 1); // 1000 ms at a 5 s tick
    }

    void sampleDoesNotAllocate()
    {
        if constexpr (!qk::test::AllocProbe::kAvailable) {
            QSKIP("allocation probe needs glibc and no AddressSanitizer");
        }
        PluginLoader loader;
        const auto plugin = loader.load("example-hello");
        QVERIFY(plugin != nullptr);
        MetricRegistry registry(64);
        QTest::ignoreMessage(QtInfoMsg, "qkrellm: plugin 'example-hello': example-hello: created");
        const auto monitor = PluginMonitor::create(plugin, registry, kTick);
        QVERIFY(monitor);
        monitor->sample(); // warm-up
        qk::test::AllocProbe::start();
        for (int i = 0; i < 1000; ++i) {
            monitor->sample();
        }
        QCOMPARE(qk::test::AllocProbe::stop().calls, 0L);
    }

    void monitorKeepsLibraryLoaded()
    {
        // A monitor may outlive its loader (declaration order in a caller): the library
        // must stay mapped until the monitor is gone.
        std::unique_ptr<PluginMonitor> monitor;
        MetricRegistry registry(8);
        {
            PluginLoader loader;
            const auto plugin = loader.load("example-hello");
            QVERIFY(plugin != nullptr);
            QTest::ignoreMessage(QtInfoMsg,
                                 "qkrellm: plugin 'example-hello': example-hello: created");
            monitor = PluginMonitor::create(plugin, registry, kTick);
        }
        QVERIFY(monitor);
        monitor->sample();
        monitor.reset(); // destroy() still callable
    }

    void nothingLoadedUntilAsked()
    {
        // No warning, no search: the constructor and destructor alone touch nothing.
        const PluginLoader loader;
        QVERIFY(!PluginLoader::searchPath().empty());
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestPluginHost)
#include "tst_pluginhost.moc"
