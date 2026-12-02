// SPDX-License-Identifier: GPL-3.0-or-later
// The plugin host against real .so files: the example plugin and the misbehaving ones of
// tests/unit/plugins (QKRELLM_PLUGIN_PATH points at both build directories).
#include "allocprobe.h"
#include "core/metricregistry.h"
#include "pluginhost/plugininstances.h"
#include "pluginhost/pluginloader.h"
#include "pluginhost/pluginmonitor.h"
#include "pluginhost/pluginoptions.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

using qk::core::MetricRegistry;
using qk::pluginhost::PluginLoader;
using qk::pluginhost::PluginMonitor;
using qk::pluginhost::PluginOptions;

// The bundled plugins that are built (QKRELLM_PLUGIN_*, tests/unit/CMakeLists.txt): the
// tests of a plugin that is not built are skipped, the host's own tests always run.
#ifndef QK_HAVE_CPUFREQ
#define QK_HAVE_CPUFREQ 1
#endif
#ifndef QK_HAVE_MOON
#define QK_HAVE_MOON 1
#endif
#ifndef QK_HAVE_PING
#define QK_HAVE_PING 1
#endif
namespace {

constexpr std::chrono::milliseconds kTick{1000};

float latest(const MetricRegistry& registry, qk::core::MetricHandle h)
{
    return registry.history(h).latest();
}

constexpr const char* kSysFixture = QK_FIXTURES_DIR "/sys/linux-6.18-x86_64-20cpu";

/// Frequency in Hz of `cpus` as the fixture files say (avg file first, as the plugin): the
/// mean, or with `fastest` the highest.
double fixtureMean(int first, int last, bool fastest = false)
{
    double sum = 0.0;
    double max = 0.0;
    for (int cpu = first; cpu <= last; ++cpu) {
        const QString dir = QStringLiteral("%1/devices/system/cpu/cpu%2/cpufreq/")
                                .arg(QLatin1StringView(kSysFixture))
                                .arg(cpu);
        QFile f(dir + QStringLiteral("cpuinfo_avg_freq"));
        if (!f.open(QIODevice::ReadOnly)) {
            f.setFileName(dir + QStringLiteral("scaling_cur_freq"));
            if (!f.open(QIODevice::ReadOnly)) {
                return -1.0;
            }
        }
        const double khz = f.readAll().trimmed().toDouble();
        sum += khz;
        max = std::max(max, khz);
    }
    return (fastest ? max : sum / (last - first + 1)) * 1000.0;
}

bool writeFile(const QString& path, const QByteArray& text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(text) == text.size();
}

/// cpufreq created with its sysfs root at `root`.
std::unique_ptr<PluginMonitor> cpufreqAt(PluginLoader& loader, MetricRegistry& registry,
                                         const QByteArray& root,
                                         const qk::core::PluginSettings& settings = {})
{
    qputenv("QKRELLM_CPUFREQ_SYSFS", root);
    const auto plugin = loader.load("cpufreq");
    auto monitor = plugin ? PluginMonitor::create(plugin, registry, kTick, settings) : nullptr;
    qunsetenv("QKRELLM_CPUFREQ_SYSFS");
    return monitor;
}

using namespace std::chrono_literals;

/// The host's warning for a bad set_image_rgba() call.
constexpr const char* kRgbaWarning =
    "set_image_rgba() ignored: size outside 1..1024, or stride below 4 * width or above 64 KiB";

/// True when net.ipv4.ping_group_range lets this process open unprivileged ICMP sockets.
bool pingAllowed()
{
    QFile f(QStringLiteral("/proc/sys/net/ipv4/ping_group_range"));
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QList<QByteArray> range = f.readAll().simplified().split(' ');
    if (range.size() != 2) {
        return false;
    }
    // The kernel accepts the primary group or any supplementary one.
    std::vector<gid_t> groups(static_cast<std::size_t>(std::max(getgroups(0, nullptr), 0)) + 1);
    const int count = getgroups(static_cast<int>(groups.size() - 1), groups.data());
    groups.resize(static_cast<std::size_t>(std::max(count, 0)));
    groups.push_back(getgid());
    return std::ranges::any_of(groups, [&range](gid_t g) {
        const auto gid = static_cast<qlonglong>(g);
        return range[0].toLongLong() <= gid && gid <= range[1].toLongLong();
    });
}

/// The "text-image" test plugin in `mode` (see textimageplugin.c).
std::unique_ptr<PluginMonitor> textImage(PluginLoader& loader, MetricRegistry& registry, int mode)
{
    const auto plugin = loader.load("text-image");
    return plugin ? PluginMonitor::create(plugin, registry, kTick, {{"mode", std::to_string(mode)}})
                  : nullptr;
}

/// The moon plugin at `unixSeconds` (QKRELLM_MOON_TIME) with `settings`.
std::unique_ptr<PluginMonitor> moonAt(PluginLoader& loader, MetricRegistry& registry,
                                      qint64 unixSeconds,
                                      const qk::core::PluginSettings& settings = {})
{
    qputenv("QKRELLM_MOON_TIME", QByteArray::number(unixSeconds));
    const auto plugin = loader.load("moon");
    auto monitor = plugin ? PluginMonitor::create(plugin, registry, kTick, settings) : nullptr;
    qunsetenv("QKRELLM_MOON_TIME");
    return monitor;
}

/// The bytes of a committed moon frame.
QByteArray moonFrame(int index)
{
    QFile f(QStringLiteral(QK_FIXTURES_DIR "/../../plugins/moon/frames/moon-%1.png")
                .arg(index, 2, 10, QLatin1Char('0')));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QByteArray bytesOf(const qk::pluginhost::PluginImage& image)
{
    QByteArray bytes(static_cast<qsizetype>(image.bytes.size()), Qt::Uninitialized);
    std::ranges::copy(image.bytes, bytes.begin());
    return bytes;
}

constexpr qint64 kFullMoon = 1706205600;     // 2024-01-25 18:00 UTC
constexpr qint64 kFirstQuarter = 1705549980; // 2024-01-18 03:53 UTC

/// The ping plugin with `settings`.
std::unique_ptr<PluginMonitor> pingMonitor(PluginLoader& loader, MetricRegistry& registry,
                                           const qk::core::PluginSettings& settings)
{
    const auto plugin = loader.load("ping");
    return plugin ? PluginMonitor::create(plugin, registry, kTick, settings) : nullptr;
}

/// Short limits for the slow-plugin tests (the defaults are 2 s and 30 s).
constexpr qk::pluginhost::PluginLimits kFastLimits{.stopWait = 100ms, .longSample = 200ms};

/// The "slow" test plugin (QK_PLUGIN_SLOW) with `settings`.
std::unique_ptr<PluginMonitor> slowMonitor(PluginLoader& loader, MetricRegistry& registry,
                                           const qk::core::PluginSettings& settings = {},
                                           qk::pluginhost::PluginLimits limits = kFastLimits)
{
    const auto plugin = loader.load("slow");
    return plugin ? PluginMonitor::create(plugin, registry, kTick, settings, limits) : nullptr;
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
                 std::string("plugin.example-hello.count"));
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
        QTest::newRow("version") << "bad-version"
                                 << "is built for plugin ABI 2.0; this qkrellm takes 1.x";
        QTest::newRow("entry") << "no-entry" << "does not export qk_plugin_entry";
        QTest::newRow("sample") << "null-sample" << "without create, sample or destroy";
        QTest::newRow("missing") << "nonexistent" << "not found";
        QTest::newRow("name") << "../plugins/example-hello" << "invalid plugin name";
        QTest::newRow("reserved") << "reserved"
                                  << "unknown descriptor flags or reserved fields set";
        QTest::newRow("flags") << "flags" << "unknown descriptor flags or reserved fields set";
        QTest::newRow("id") << "null-id" << "without id, name or version";
    }

    void loadsSlowFlag()
    {
        PluginLoader loader;
        const auto plugin = loader.load("slow");
        QVERIFY(plugin != nullptr);
        QCOMPARE(plugin->descriptor->flags, std::uint32_t{QK_PLUGIN_SLOW});
    }

    void acceptsNewerMinor()
    {
        PluginLoader loader;
        const auto plugin = loader.load("newer-minor"); // a plugin built for a later 1.x
        QVERIFY(plugin != nullptr);
        MetricRegistry registry(8);
        const auto monitor = PluginMonitor::create(plugin, registry, kTick);
        QVERIFY(monitor);
        monitor->sample();
        QCOMPARE(latest(registry, monitor->rows()[0].metric), 1.0F);
    }

    void refusesOldMajor()
    {
        PluginLoader loader;
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral(
                                 "^qkrellm: plugin 'old-major': /.*/old-major\\.so is built for "
                                 "plugin ABI 0\\.0; this qkrellm takes 1\\.x: rebuild or remove "
                                 "it$")));
        QVERIFY(loader.load("old-major") == nullptr); // one warning, not two
    }

    void olderCopyDoesNotHideNewer()
    {
        // A 0.x build left in an earlier directory of the search path (e.g. the user's data
        // directory) is skipped with a warning naming it; the 1.x build further on is used.
        QTemporaryDir older;
        QTemporaryDir newer;
        PluginLoader probe; // the test plugins' directory (old-major.so lives there too)
        const auto testPlugin = probe.load("text-image");
        QVERIFY(testPlugin != nullptr);
        const QString plugins = QString::fromStdString(testPlugin->dir);
        QVERIFY(QFile::copy(plugins + QStringLiteral("/old-major.so"),
                            older.filePath(QStringLiteral("dup.so"))));
        QVERIFY(QFile::copy(plugins + QStringLiteral("/text-image.so"),
                            newer.filePath(QStringLiteral("dup.so"))));
        const QByteArray saved = qgetenv("QKRELLM_PLUGIN_PATH");
        qputenv("QKRELLM_PLUGIN_PATH", (older.path() + u':' + newer.path()).toLocal8Bit());
        PluginLoader loader;
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral(
                                 "^qkrellm: plugin 'dup': .*dup\\.so is built for plugin ABI "
                                 "0\\.0; this qkrellm takes 1\\.x: rebuild or remove it$")));
        const auto plugin = loader.load("dup");
        qputenv("QKRELLM_PLUGIN_PATH", saved);
        QVERIFY(plugin != nullptr);
        QCOMPARE(QString::fromStdString(plugin->dir), QFileInfo(newer.path()).canonicalFilePath());
    }

    void acceptsLargerStructs()
    {
        PluginLoader loader;
        const auto plugin = loader.load("larger");
        QVERIFY(plugin != nullptr);
        MetricRegistry registry(8);
        const auto monitor = PluginMonitor::create(plugin, registry, kTick, {{"big", "false"}});
        QVERIFY(monitor);
        QCOMPARE(monitor->rows().size(), std::size_t{1});
        QCOMPARE(monitor->rows()[0].label, std::string("Larger"));
        monitor->sample();
        QCOMPARE(latest(registry, monitor->rows()[0].metric), 1.0F);
    }

    void refusesSmallerThanV10()
    {
        PluginLoader loader;
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(
                                               "plugin 'small': .*descriptor too small")));
        QVERIFY(loader.load("small") == nullptr);
    }

    void advisoryFlagsIgnored()
    {
        // Bits 16..31 of the descriptor and row flags are advisory: a later 1.x may define
        // them, and a host that does not know them carries on.
        PluginLoader loader;
        const auto plugin = loader.load("advisory-flags");
        QVERIFY(plugin != nullptr);
        MetricRegistry registry(8);
        const auto monitor = PluginMonitor::create(plugin, registry, kTick);
        QVERIFY(monitor);
        QCOMPARE(monitor->rows().size(), std::size_t{1});
        QVERIFY(monitor->rows()[0].chart);
    }

    void refusesTinyDescriptor()
    {
        PluginLoader loader;
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(
                                               "plugin 'tiny': .*descriptor too small")));
        QVERIFY(loader.load("tiny") == nullptr);
    }

    void rejectsNonElf()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.filePath(QStringLiteral("garbage.so")), "not an ELF file\n"));
        const QByteArray saved = qgetenv("QKRELLM_PLUGIN_PATH");
        qputenv("QKRELLM_PLUGIN_PATH", dir.path().toLocal8Bit());
        PluginLoader loader;
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("^qkrellm: plugin 'garbage': "
                                                               "cannot load: ")));
        const auto plugin = loader.load("garbage");
        qputenv("QKRELLM_PLUGIN_PATH", saved);
        QVERIFY(plugin == nullptr);
    }

    void retriesAfterForgetFailures()
    {
        PluginLoader loader;
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(
                                               "^qkrellm: plugin 'nonexistent': not found")));
        QVERIFY(loader.load("nonexistent") == nullptr);
        QVERIFY(loader.load("nonexistent") == nullptr); // silent
        loader.forgetFailures();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(
                                               "^qkrellm: plugin 'nonexistent': not found")));
        QVERIFY(loader.load("nonexistent") == nullptr); // looked for (and reported) again
        QCOMPARE(loader.lookups(), std::size_t{3});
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
        for (const char* name : {"create-fails", "no-rows", "null-instance", "rows-then-fail"}) {
            const auto plugin = loader.load(name);
            QVERIFY(plugin != nullptr);
            QTest::ignoreMessage(
                QtWarningMsg,
                QRegularExpression(QStringLiteral("^qkrellm: plugin '%1': (create\\(\\) failed|"
                                                  "declares no rows)")
                                       .arg(QLatin1StringView(name))));
            QVERIFY(PluginMonitor::create(plugin, registry, kTick) == nullptr);
        }
        QCOMPARE(registry.size(), std::size_t{0}); // rows of a failed create() not registered
    }

    void invalidRowsAreRejected()
    {
        PluginLoader loader;
        const auto plugin = loader.load("bad-rows");
        QVERIFY(plugin != nullptr);
        MetricRegistry registry(8);
        const auto rejected = [](const char* why) {
            QTest::ignoreMessage(
                QtWarningMsg, QStringLiteral("qkrellm: plugin 'bad-rows': add_row() rejected: %1")
                                  .arg(QLatin1StringView(why))
                                  .toLatin1()
                                  .constData());
        };
        rejected("key missing or not [a-z0-9-]+"); // "Bad Key"
        rejected("key missing or not [a-z0-9-]+"); // NULL
        rejected("reserved0 or unknown flags set");
        rejected("reserved0 or unknown flags set");
        rejected("key repeated");
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'bad-rows': push() ignored (only from the thread "
                             "inside sample())");
        const auto monitor = PluginMonitor::create(plugin, registry, kTick);
        QVERIFY(monitor);
        QCOMPARE(monitor->rows().size(), std::size_t{1});
        QCOMPARE(registry.info(monitor->rows()[0].metric).id, std::string("plugin.bad-rows.good"));
    }

    void otherThreadsAndOutOfRangeValues()
    {
        PluginLoader loader;
        const auto plugin = loader.load("thread");
        QVERIFY(plugin != nullptr);
        MetricRegistry registry(8);
        const auto monitor = PluginMonitor::create(plugin, registry, kTick);
        QVERIFY(monitor);
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'thread': push() ignored (only from the thread "
                             "inside sample())");
        monitor->sample();
        QVERIFY(std::isnan(latest(registry, monitor->rows()[0].metric))); // thread push ignored
        QCOMPARE(latest(registry, monitor->rows()[1].metric), std::numeric_limits<float>::max());
        QVERIFY(std::isnan(latest(registry, monitor->rows()[2].metric))); // inf = no value
    }

    void pluginDirIsAbsolute()
    {
        PluginLoader loader;
        const auto plugin = loader.load("example-hello");
        QVERIFY(plugin != nullptr);
        QVERIFY(QDir::isAbsolutePath(QString::fromStdString(plugin->dir)));
        QCOMPARE(QString::fromStdString(plugin->dir),
                 QDir(QString::fromStdString(plugin->dir)).canonicalPath());
    }

    void errorsGiveNaNAndOneWarning()
    {
        PluginLoader loader;
        const auto plugin = loader.load("errors");
        QVERIFY(plugin != nullptr);
        MetricRegistry registry(64);
        const auto monitor = PluginMonitor::create(plugin, registry, kTick);
        QVERIFY(monitor);
        QCOMPARE(monitor->samplePeriodTicks(), 3); // 2500 ms at 1 s, rounded
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'errors': add_row() ignored (only from the "
                             "thread inside create())");
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'errors': push() to an unknown row ignored");
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'errors': sample() failed 10 times in a row");
        for (int tick = 0; tick < 36; ++tick) { // 12 rounds of 3 ticks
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
        QCOMPARE(fast->samplePeriodTicks(), 1); // 1000 ms at a 5 s tick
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

    void slowSampleRunsOnItsOwnThread()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = slowMonitor(loader, registry);
        QVERIFY(monitor);
        QVERIFY(monitor->slow());
        QCOMPARE(monitor->periodTicks(), 1);
        monitor->sample(); // starts round 1
        QVERIFY(monitor->waitIdle(5s));
        monitor->sample(); // publishes it, starts round 2
        QCOMPARE(registry.history(monitor->rows()[0].metric).size(), std::size_t{1});
        QCOMPARE(latest(registry, monitor->rows()[0].metric), 1.0F);
        QCOMPARE(latest(registry, monitor->rows()[1].metric), 1.0F); // another thread
        QVERIFY(monitor->waitIdle(5s));
    }

    void slowValuesPublishedAtNextTick()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = slowMonitor(loader, registry);
        QVERIFY(monitor);
        monitor->sample();
        QVERIFY(monitor->waitIdle(5s));
        QCOMPARE(registry.history(monitor->rows()[0].metric).size(), std::size_t{0});
        monitor->sample();
        QCOMPARE(registry.history(monitor->rows()[0].metric).size(), std::size_t{1});
        QVERIFY(monitor->waitIdle(5s));
    }

    void slowSkippedRoundIsNaN()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = slowMonitor(loader, registry, {{"delayMs", "300"}},
                                         {.stopWait = 2s, .longSample = 30s});
        QVERIFY(monitor);
        const auto metric = monitor->rows()[0].metric;
        monitor->sample(); // round 1 starts
        monitor->sample(); // round 2 due while round 1 runs: skipped
        QVERIFY(monitor->sampling());
        QCOMPARE(registry.history(metric).size(), std::size_t{1});
        QVERIFY(std::isnan(latest(registry, metric)));
        QVERIFY(monitor->waitIdle(5s));
        monitor->sample(); // round 1 published, round 3 starts
        QCOMPARE(registry.history(metric).size(), std::size_t{2});
        QCOMPARE(latest(registry, metric), 1.0F);
        QVERIFY(monitor->waitIdle(5s));
    }

    void slowPeriodCountsTicks()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = slowMonitor(loader, registry, {{"interval", "3"}});
        QVERIFY(monitor);
        QCOMPARE(monitor->periodTicks(), 1); // the monitor counts its own period
        const auto metric = monitor->rows()[0].metric;
        for (int tick = 0; tick < 7; ++tick) { // rounds start at ticks 0, 3 and 6
            monitor->sample();
            QVERIFY(monitor->waitIdle(5s));
        }
        QCOMPARE(registry.history(metric).size(), std::size_t{2}); // round 3 not published yet
        QCOMPARE(latest(registry, metric), 2.0F);
    }

    void slowLongSampleWarnsOnce()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        // interval=60: no second round starts while the loop below ticks.
        const auto monitor = slowMonitor(loader, registry, {{"delayMs", "700"}, {"interval", "60"}},
                                         {.stopWait = 2s, .longSample = 200ms});
        QVERIFY(monitor);
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral(
                                 "plugin 'slow': sample\\(\\) still running after \\d+ ms")));
        monitor->sample();
        while (monitor->sampling()) {
            std::this_thread::sleep_for(100ms);
            monitor->sample(); // every tick checks; only one warning
        }
        QVERIFY(monitor->waitIdle(5s));
    }

    void abandonedSampleIsLeakedSafely()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        auto monitor = slowMonitor(loader, registry, {{"delayMs", "1500"}});
        QVERIFY(monitor);
        monitor->sample();
        QTRY_VERIFY(monitor->insideSample()); // the worker is in sample(), not just asked
        QTest::ignoreMessage(
            QtWarningMsg, QRegularExpression(QStringLiteral(
                              "plugin 'slow': sample\\(\\) did not return in 100 ms; abandoned")));
        const auto before = std::chrono::steady_clock::now();
        monitor.reset();
        QVERIFY(std::chrono::steady_clock::now() - before < 1s);
        std::this_thread::sleep_for(2s); // the late sample() returns into the kept context
    }

    void quitStopsStuckPluginsTogether()
    {
        // Quitting with several stuck slow plugins waits one stopWait in all, not one each.
        MetricRegistry registry(8);
        auto instances = std::make_unique<qk::pluginhost::PluginInstances>(
            qk::pluginhost::PluginLimits{.stopWait = 300ms, .longSample = 30s});
        const qk::core::PluginSettings stuck{{"delayMs", "1500"}};
        instances->beginBuild();
        auto a = instances->acquire("slow", stuck, registry, kTick);
        auto b = instances->acquire("slow2", stuck, registry, kTick);
        instances->endBuild();
        QVERIFY(a && b);
        a->sample();
        b->sample();
        QTRY_VERIFY(a->insideSample() && b->insideSample()); // stuck, not merely requested
        a.reset();
        b.reset();
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("plugin 'slow': .* abandoned")));
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral("plugin 'slow2': .* abandoned")));
        const auto before = std::chrono::steady_clock::now();
        instances.reset();
        const auto elapsed = std::chrono::steady_clock::now() - before;
        QVERIFY2(elapsed < 550ms, "the stuck plugins were waited for one after another");
        std::this_thread::sleep_for(2s); // the late sample()s return into the kept contexts
    }

    void stopBeforeTheWorkerStartsIsNotAbandoned()
    {
        // A round requested but not yet picked up by the worker must not count as a stuck
        // sample(): destroying the monitor right away is quick and destroys the instance.
        PluginLoader loader;
        MetricRegistry registry(8);
        for (int i = 0; i < 50; ++i) {
            auto monitor = slowMonitor(loader, registry, {}, {.stopWait = 2s, .longSample = 30s});
            QVERIFY(monitor);
            monitor->sample();
            const auto before = std::chrono::steady_clock::now();
            monitor.reset(); // failOnWarning: no "abandoned"
            QVERIFY(std::chrono::steady_clock::now() - before < 500ms);
        }
    }

    void slowForeignThreadIgnored()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = slowMonitor(loader, registry, {{"foreignPush", "true"}});
        QVERIFY(monitor);
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'slow': push() ignored (only from the thread "
                             "inside sample())");
        monitor->sample();
        QVERIFY(monitor->waitIdle(5s));
        monitor->sample();
        QCOMPARE(latest(registry, monitor->rows()[0].metric), 1.0F);
        QVERIFY(monitor->waitIdle(5s));
    }

    void slowTickDoesNotAllocate()
    {
        if constexpr (!qk::test::AllocProbe::kAvailable) {
            QSKIP("allocation probe needs glibc and no AddressSanitizer");
        }
        PluginLoader loader;
        MetricRegistry registry(64);
        const auto monitor = slowMonitor(loader, registry);
        QVERIFY(monitor);
        monitor->sample(); // warm-up: the worker's first round
        QVERIFY(monitor->waitIdle(5s));
        qk::test::AllocProbe::start();
        for (int i = 0; i < 20; ++i) {
            monitor->sample();
            QVERIFY(monitor->waitIdle(5s));
        }
        QCOMPARE(qk::test::AllocProbe::stop().calls, 0L);
    }

    void pingNeedsHosts()
    {
        if (!QK_HAVE_PING) {
            QSKIP("ping not built (QKRELLM_PLUGIN_PING=OFF)");
        }
        PluginLoader loader;
        MetricRegistry registry(8);
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'ping': set the hosts to ping (option hosts)");
        QTest::ignoreMessage(QtWarningMsg, "qkrellm: plugin 'ping': create() failed");
        QVERIFY(!pingMonitor(loader, registry, {}));
        QCOMPARE(registry.size(), std::size_t{0});
    }

    void pingRowsFromHosts()
    {
        if (!QK_HAVE_PING) {
            QSKIP("ping not built (QKRELLM_PLUGIN_PING=OFF)");
        }
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor =
            pingMonitor(loader, registry, {{"hosts", "127.0.0.1=local, 127.0.0.1, ::1"}});
        QVERIFY(monitor);
        QVERIFY(monitor->slow());
        QCOMPARE(monitor->periodTicks(), 1);
        const auto& rows = monitor->rows();
        QCOMPARE(rows.size(), std::size_t{3});
        QCOMPARE(rows[0].key, std::string("127-0-0-1"));
        QCOMPARE(rows[1].key, std::string("127-0-0-1-2"));
        QCOMPARE(rows[2].key, std::string("--1"));
        QCOMPARE(rows[0].label, std::string("local"));
        QCOMPARE(rows[1].label, std::string("127.0.0.1"));
        QCOMPARE(rows[2].label, std::string("::1"));
        QCOMPARE(rows[0].format, std::uint32_t{QK_FORMAT_MILLISECONDS});
        QVERIFY(rows[0].chart);
    }

    void pingLongHostNameWarns()
    {
        if (!QK_HAVE_PING) {
            QSKIP("ping not built (QKRELLM_PLUGIN_PING=OFF)");
        }
        // A name the plugin cannot keep (256+ characters) is reported, not dropped silently.
        PluginLoader loader;
        MetricRegistry registry(8);
        const std::string longName(300, 'a');
        QTest::ignoreMessage(QtWarningMsg,
                             QRegularExpression(QStringLiteral(
                                 "plugin 'ping': host name too long \\(256\\+ characters\\): "
                                 "a{32}")));
        const auto monitor = pingMonitor(loader, registry, {{"hosts", longName + ", 127.0.0.1"}});
        QVERIFY(monitor);
        QCOMPARE(monitor->rows().size(), std::size_t{1});
    }

    void pingTimeoutBelowTheStopWait()
    {
        if (!QK_HAVE_PING) {
            QSKIP("ping not built (QKRELLM_PLUGIN_PING=OFF)");
        }
        // A round must end before the host's 2 s stop wait, or Apply and quit would abandon
        // the instance: the timeout option stops at 1500 ms.
        PluginLoader loader;
        MetricRegistry registry(8);
        QTest::ignoreMessage(
            QtWarningMsg,
            QRegularExpression(QStringLiteral(
                "^qkrellm: plugin 'ping': timeout: invalid value '2000'; using the default 1000")));
        QVERIFY(pingMonitor(loader, registry, {{"hosts", "127.0.0.1"}, {"timeout", "2000"}}));
        QVERIFY(pingMonitor(loader, registry, {{"hosts", "127.0.0.1"}, {"timeout", "1500"}}));
    }

    void pingLoopback()
    {
        if (!QK_HAVE_PING) {
            QSKIP("ping not built (QKRELLM_PLUGIN_PING=OFF)");
        }
        if (!pingAllowed()) {
            QSKIP("net.ipv4.ping_group_range does not include this group");
        }
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = pingMonitor(loader, registry, {{"hosts", "127.0.0.1"}});
        QVERIFY(monitor);
        monitor->sample();
        QVERIFY(monitor->waitIdle(5s));
        monitor->sample();
        const float ms = latest(registry, monitor->rows()[0].metric);
        QVERIFY2(std::isfinite(ms) && ms >= 0.0F && ms < 1000.0F,
                 qPrintable(QString::number(static_cast<double>(ms))));
        QVERIFY(monitor->waitIdle(5s));
    }

    void pingUnreachable()
    {
        if (!QK_HAVE_PING) {
            QSKIP("ping not built (QKRELLM_PLUGIN_PING=OFF)");
        }
        if (!pingAllowed()) {
            QSKIP("net.ipv4.ping_group_range does not include this group");
        }
        PluginLoader loader;
        MetricRegistry registry(8);
        // 192.0.2.1 (TEST-NET-1) never answers.
        const auto monitor =
            pingMonitor(loader, registry, {{"hosts", "127.0.0.1, 192.0.2.1"}, {"timeout", "200"}});
        QVERIFY(monitor);
        monitor->sample();
        QVERIFY(monitor->waitIdle(1s)); // bounded by the timeout, not by the lost host
        monitor->sample();
        QVERIFY(std::isfinite(latest(registry, monitor->rows()[0].metric)));
        QVERIFY(std::isnan(latest(registry, monitor->rows()[1].metric)));
        QVERIFY(monitor->waitIdle(1s));
    }

    void textRowsShowSetText()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = textImage(loader, registry, 0);
        QVERIFY(monitor);
        QCOMPARE(monitor->rows()[0].format, std::uint32_t{QK_FORMAT_TEXT});
        QVERIFY(monitor->text(0).empty());
        monitor->sample();
        QVERIFY(monitor->text(0) == u"hello");
        QCOMPARE(registry.size(), std::size_t{1}); // only the NUMBER row has a metric
    }

    void textPersistsAcrossRounds()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = textImage(loader, registry, 1);
        QVERIFY(monitor);
        monitor->sample();
        monitor->sample(); // sets nothing
        QVERIFY(monitor->text(0) == u"hello");
    }

    void setTextChangesLabel()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = textImage(loader, registry, 3);
        QVERIFY(monitor);
        monitor->sample();
        QVERIFY(monitor->text(2) == u"Ticks"); // the NUMBER row's label
        monitor->sample();                     // "" restores the declared label
        QVERIFY(monitor->text(2).empty());
        QCOMPARE(latest(registry, monitor->rows()[2].metric), 2.0F);
    }

    void pushToTextRowIgnored()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = textImage(loader, registry, 8);
        QVERIFY(monitor);
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'text-image': push() to a text or picture row "
                             "ignored");
        monitor->sample();
        monitor->sample(); // once
    }

    void rowDescValidation()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        for (const char* problem : {
                 "chart on a text or picture row",
                 "picture size missing or above 256",
                 "picture size missing or above 256",
                 "picture size on a non-picture row",
                 "chart on a text or picture row",
             }) {
            QTest::ignoreMessage(QtWarningMsg,
                                 qPrintable(QStringLiteral("qkrellm: plugin 'text-image': "
                                                           "add_row() rejected: %1")
                                                .arg(QLatin1StringView(problem))));
        }
        const auto monitor = textImage(loader, registry, 9);
        QVERIFY(monitor);
        QCOMPARE(monitor->rows().size(), std::size_t{3});
        QCOMPARE(monitor->rows()[1].imageWidth, std::uint32_t{16});
    }

    void firstRoundOnFirstTick()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto plugin = loader.load("example-hello");
        QVERIFY(plugin != nullptr);
        QTest::ignoreMessage(QtInfoMsg, "qkrellm: plugin 'example-hello': example-hello: created");
        const auto monitor = PluginMonitor::create(plugin, registry, kTick, {{"interval", "60"}});
        QVERIFY(monitor);
        QCOMPARE(monitor->periodTicks(), 1);
        QCOMPARE(monitor->samplePeriodTicks(), 60);
        const auto metric = monitor->rows()[0].metric;
        monitor->sample(); // tick 1: the first round
        QCOMPARE(registry.history(metric).size(), std::size_t{1});
        for (int tick = 2; tick <= 60; ++tick) {
            monitor->sample();
        }
        QCOMPARE(registry.history(metric).size(), std::size_t{1});
        monitor->sample(); // tick 61
        QCOMPARE(registry.history(metric).size(), std::size_t{2});
    }

    void textDoesNotAllocate()
    {
        if constexpr (!qk::test::AllocProbe::kAvailable) {
            QSKIP("allocation probe needs glibc and no AddressSanitizer");
        }
        PluginLoader loader;
        MetricRegistry registry(64);
        const auto monitor = textImage(loader, registry, 2);
        QVERIFY(monitor);
        monitor->sample(); // warm-up
        qk::test::AllocProbe::start();
        for (int i = 0; i < 100; ++i) {
            monitor->sample();
        }
        QCOMPARE(qk::test::AllocProbe::stop().calls, 0L);
    }

    void imagePngPublished()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = textImage(loader, registry, 4);
        QVERIFY(monitor);
        using Kind = qk::pluginhost::PluginImage::Kind;
        QCOMPARE(monitor->image(1).kind, Kind::None);
        monitor->sample();
        const auto& image = monitor->image(1);
        QCOMPARE(image.kind, Kind::Png);
        QCOMPARE(image.bytes.size(), std::size_t{70}); // the plugin's 1x1 PNG
        QCOMPARE(image.bytes.front(), std::uint8_t{0x89});
        QCOMPARE(image.bytes.back(), std::uint8_t{0x82});
        QCOMPARE(image.generation, std::uint64_t{1});
    }

    void samePictureNotRepublished()
    {
        // Mode 4 sends the same PNG every round: the window must not decode it again.
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto same = textImage(loader, registry, 4);
        QVERIFY(same);
        for (int round = 0; round < 3; ++round) {
            same->sample();
        }
        QCOMPARE(same->image(1).generation, std::uint64_t{1});
        QCOMPARE(same->image(1).bytes.size(), std::size_t{70});
        // Mode 12 alternates a PNG and an RGBA picture: every change is published.
        MetricRegistry registry2(8);
        const auto changing = textImage(loader, registry2, 12);
        QVERIFY(changing);
        for (int round = 1; round <= 3; ++round) {
            changing->sample();
            QCOMPARE(changing->image(1).generation, static_cast<std::uint64_t>(round));
        }
        QCOMPARE(changing->image(1).kind, qk::pluginhost::PluginImage::Kind::Png);
    }

    void imageRgbaStrideRemoved()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = textImage(loader, registry, 5);
        QVERIFY(monitor);
        monitor->sample();
        const auto& image = monitor->image(1);
        QCOMPARE(image.kind, qk::pluginhost::PluginImage::Kind::Rgba);
        QCOMPARE(image.width, std::uint32_t{4});
        QCOMPARE(image.height, std::uint32_t{2});
        QCOMPARE(image.bytes.size(), std::size_t{32});
        QCOMPARE(image.bytes[15], std::uint8_t{15}); // first line: bytes 0..15
        QCOMPARE(image.bytes[16], std::uint8_t{20}); // second line starts at the stride
        QCOMPARE(image.bytes[31], std::uint8_t{35});
    }

    void imageKeptAcrossRounds()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = textImage(loader, registry, 6);
        QVERIFY(monitor);
        monitor->sample();
        monitor->sample(); // sends nothing
        QCOMPARE(monitor->image(1).generation, std::uint64_t{1});
        QCOMPARE(monitor->image(1).kind, qk::pluginhost::PluginImage::Kind::Png);
    }

    void badImageCallsRejected()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = textImage(loader, registry, 7);
        QVERIFY(monitor);
        for (const char* message : {
                 "set_image_png() ignored: not an IMAGE row",
                 "set_image_png() ignored: not a PNG file",
                 "set_image_png() ignored: larger than 1 MiB",
                 "set_image_png() ignored: picture size outside 1..1024",
                 kRgbaWarning,
             }) {
            QTest::ignoreMessage(QtWarningMsg,
                                 qPrintable(QStringLiteral("qkrellm: plugin 'text-image': %1")
                                                .arg(QLatin1StringView(message))));
        }
        monitor->sample();
        monitor->sample(); // one warning per kind
        QCOMPARE(monitor->image(1).generation, std::uint64_t{0});
    }

    void setTextWarningsSeparate()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = textImage(loader, registry, 10);
        QVERIFY(monitor);
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'text-image': set_text() to an unknown row ignored");
        QTest::ignoreMessage(QtWarningMsg, "qkrellm: plugin 'text-image': set_text() ignored (only "
                                           "from the thread inside sample())");
        monitor->sample();
        QVERIFY(monitor->text(0).empty());
    }

    void rgbaHugeStride()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = textImage(loader, registry, 11);
        QVERIFY(monitor);
        QTest::ignoreMessage(QtWarningMsg,
                             qPrintable(QStringLiteral("qkrellm: plugin 'text-image': %1")
                                            .arg(QLatin1StringView(kRgbaWarning))));
        monitor->sample();
        QCOMPARE(monitor->image(1).generation, std::uint64_t{0});
    }

    void slowImageHandedOverAtTick()
    {
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = slowMonitor(loader, registry, {{"image", "true"}});
        QVERIFY(monitor);
        monitor->sample();
        QVERIFY(monitor->waitIdle(5s));
        QCOMPARE(monitor->image(2).generation, std::uint64_t{0}); // not before the next tick
        monitor->sample();
        QCOMPARE(monitor->image(2).generation, std::uint64_t{1});
        QCOMPARE(monitor->image(2).bytes.size(), std::size_t{16});
        QVERIFY(monitor->waitIdle(5s));
    }

    void moonFullMoon()
    {
        if (!QK_HAVE_MOON) {
            QSKIP("moon not built (QKRELLM_PLUGIN_MOON=OFF)");
        }
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = moonAt(loader, registry, kFullMoon);
        QVERIFY(monitor);
        QCOMPARE(monitor->rows().size(), std::size_t{2});
        QCOMPARE(monitor->rows()[0].format, std::uint32_t{QK_FORMAT_IMAGE});
        QCOMPARE(monitor->rows()[0].imageWidth, std::uint32_t{48});
        QCOMPARE(monitor->rows()[1].format, std::uint32_t{QK_FORMAT_TEXT});
        QCOMPARE(monitor->rows()[1].label, std::string("Moon"));
        QCOMPARE(monitor->samplePeriodTicks(), 3600);
        monitor->sample();
        QVERIFY(monitor->text(1) == u"Full");
        const auto& image = monitor->image(0);
        QCOMPARE(image.kind, qk::pluginhost::PluginImage::Kind::Png);
        QVERIFY(!moonFrame(16).isEmpty());
        QCOMPARE(bytesOf(image), moonFrame(16));
    }

    void moonSouthernMirrors()
    {
        if (!QK_HAVE_MOON) {
            QSKIP("moon not built (QKRELLM_PLUGIN_MOON=OFF)");
        }
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = moonAt(loader, registry, kFirstQuarter, {{"southern", "true"}});
        QVERIFY(monitor);
        monitor->sample();
        QCOMPARE(bytesOf(monitor->image(0)), moonFrame(24));
        QVERIFY(monitor->text(1) == u"50%" || monitor->text(1) == u"51%" ||
                monitor->text(1) == u"49%");
    }

    void moonTimeZeroIsTheEpoch()
    {
        if (!QK_HAVE_MOON) {
            QSKIP("moon not built (QKRELLM_PLUGIN_MOON=OFF)");
        }
        // QKRELLM_MOON_TIME=0 is 1970-01-01 00:00 UTC (a last quarter: 50%, frame 24), not
        // "unset".
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = moonAt(loader, registry, 0);
        QVERIFY(monitor);
        monitor->sample();
        QVERIFY(monitor->text(1) == u"50%");
        QCOMPARE(bytesOf(monitor->image(0)), moonFrame(24));
    }

    void moonPictureOnlyOnChange()
    {
        if (!QK_HAVE_MOON) {
            QSKIP("moon not built (QKRELLM_PLUGIN_MOON=OFF)");
        }
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor =
            moonAt(loader, registry, kFullMoon, {{"interval", "1"}}); // a round every tick
        QVERIFY(monitor);
        monitor->sample();
        monitor->sample();
        QCOMPARE(monitor->image(0).generation, std::uint64_t{1});
    }

    void moonWithoutFramesDrawsTheDisc()
    {
        if (!QK_HAVE_MOON) {
            QSKIP("moon not built (QKRELLM_PLUGIN_MOON=OFF)");
        }
        QTemporaryDir dir;
        PluginLoader probe;
        const auto installed = probe.load("moon");
        QVERIFY(installed != nullptr);
        QVERIFY(QFile::copy(QString::fromStdString(installed->dir + "/moon.so"),
                            dir.filePath(QStringLiteral("moon.so"))));
        const QByteArray saved = qgetenv("QKRELLM_PLUGIN_PATH");
        qputenv("QKRELLM_PLUGIN_PATH", dir.path().toLocal8Bit());
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = moonAt(loader, registry, kFullMoon);
        qputenv("QKRELLM_PLUGIN_PATH", saved);
        QVERIFY(monitor);
        QTest::ignoreMessage(QtInfoMsg,
                             "qkrellm: plugin 'moon': picture frames not found; drawing the moon");
        monitor->sample();
        const auto& image = monitor->image(0);
        QCOMPARE(image.kind, qk::pluginhost::PluginImage::Kind::Rgba);
        QCOMPARE(image.width, std::uint32_t{96});
        QCOMPARE(image.height, std::uint32_t{96});
        QVERIFY(monitor->text(1) == u"Full");
    }

    void moonDoesNotAllocate()
    {
        if (!QK_HAVE_MOON) {
            QSKIP("moon not built (QKRELLM_PLUGIN_MOON=OFF)");
        }
        if constexpr (!qk::test::AllocProbe::kAvailable) {
            QSKIP("allocation probe needs glibc and no AddressSanitizer");
        }
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = moonAt(loader, registry, kFullMoon, {{"interval", "1"}});
        QVERIFY(monitor);
        monitor->sample(); // the picture: allowed to allocate
        qk::test::AllocProbe::start();
        for (int i = 0; i < 10; ++i) {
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

    void cpufreqHybridFixture()
    {
        if (!QK_HAVE_CPUFREQ) {
            QSKIP("cpufreq not built (QKRELLM_PLUGIN_CPUFREQ=OFF)");
        }
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = cpufreqAt(loader, registry, kSysFixture);
        QVERIFY(monitor);
        QCOMPARE(monitor->rows().size(), std::size_t{2});
        QCOMPARE(monitor->rows()[0].label, std::string("P-cores"));
        QCOMPARE(monitor->rows()[1].label, std::string("E-cores"));
        QCOMPARE(monitor->rows()[0].format, std::uint32_t{QK_FORMAT_HERTZ});
        QVERIFY(monitor->rows()[0].chart);
        QCOMPARE(monitor->rows()[0].chartMax, 2.3e9); // highest cpuinfo_max_freq of the group
        QCOMPARE(monitor->rows()[1].chartMax, 1.7e9);
        monitor->sample();
        const double p = fixtureMean(0, 11);
        const double e = fixtureMean(12, 19);
        QVERIFY(p > 0.0 && e > 0.0);
        QCOMPARE(latest(registry, monitor->rows()[0].metric), static_cast<float>(p));
        QCOMPARE(latest(registry, monitor->rows()[1].metric), static_cast<float>(e));
    }

    void cpufreqNonHybrid()
    {
        if (!QK_HAVE_CPUFREQ) {
            QSKIP("cpufreq not built (QKRELLM_PLUGIN_CPUFREQ=OFF)");
        }
        QTemporaryDir root;
        QVERIFY(writeFile(root.filePath(QStringLiteral("devices/system/cpu/present")), "0-1\n"));
        QVERIFY(writeFile(
            root.filePath(QStringLiteral("devices/system/cpu/cpu0/cpufreq/scaling_cur_freq")),
            "800000\n"));
        QVERIFY(writeFile(
            root.filePath(QStringLiteral("devices/system/cpu/cpu1/cpufreq/scaling_cur_freq")),
            "1200000\n"));
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = cpufreqAt(loader, registry, root.path().toLocal8Bit());
        QVERIFY(monitor);
        QCOMPARE(monitor->rows().size(), std::size_t{1});
        QCOMPARE(monitor->rows()[0].label, std::string("CPU"));
        QCOMPARE(monitor->rows()[0].chartMax, 0.0); // no cpuinfo_max_freq: automatic
        monitor->sample();
        QCOMPARE(latest(registry, monitor->rows()[0].metric), 1.0e9F); // (0.8 + 1.2) / 2 GHz
    }

    void cpufreqFallsBackWhenAvgUnreadable()
    {
        if (!QK_HAVE_CPUFREQ) {
            QSKIP("cpufreq not built (QKRELLM_PLUGIN_CPUFREQ=OFF)");
        }
        // cpuinfo_avg_freq that opens but cannot be read (arm64 idle domains: EIO; here a
        // directory: EISDIR) must not hide scaling_cur_freq.
        QTemporaryDir root;
        QVERIFY(writeFile(root.filePath(QStringLiteral("devices/system/cpu/present")), "0\n"));
        QVERIFY(QDir().mkpath(
            root.filePath(QStringLiteral("devices/system/cpu/cpu0/cpufreq/cpuinfo_avg_freq"))));
        QVERIFY(writeFile(
            root.filePath(QStringLiteral("devices/system/cpu/cpu0/cpufreq/scaling_cur_freq")),
            "1200000\n"));
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = cpufreqAt(loader, registry, root.path().toLocal8Bit());
        QVERIFY(monitor);
        monitor->sample();
        QCOMPARE(latest(registry, monitor->rows()[0].metric), 1.2e9F);
    }

    void cpufreqFallsBackWhenAvgStopsReading()
    {
        if (!QK_HAVE_CPUFREQ) {
            QSKIP("cpufreq not built (QKRELLM_PLUGIN_CPUFREQ=OFF)");
        }
        // The failure can come and go with the CPU's idle state: a read that fails later
        // must also fall back, not drop the CPU.
        QTemporaryDir root;
        const QString dir = root.filePath(QStringLiteral("devices/system/cpu/cpu0/cpufreq/"));
        QVERIFY(writeFile(root.filePath(QStringLiteral("devices/system/cpu/present")), "0\n"));
        QVERIFY(writeFile(dir + QStringLiteral("cpuinfo_avg_freq"), "800000\n"));
        QVERIFY(writeFile(dir + QStringLiteral("scaling_cur_freq"), "1200000\n"));
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = cpufreqAt(loader, registry, root.path().toLocal8Bit());
        QVERIFY(monitor);
        monitor->sample();
        QCOMPARE(latest(registry, monitor->rows()[0].metric), 0.8e9F);
        QVERIFY(writeFile(dir + QStringLiteral("cpuinfo_avg_freq"), "")); // reads nothing now
        monitor->sample();
        QCOMPARE(latest(registry, monitor->rows()[0].metric), 1.2e9F);
    }

    void cpufreqPartlyUnreadable()
    {
        if (!QK_HAVE_CPUFREQ) {
            QSKIP("cpufreq not built (QKRELLM_PLUGIN_CPUFREQ=OFF)");
        }
        QTemporaryDir root; // three CPUs, one without a frequency file (offline)
        QVERIFY(writeFile(root.filePath(QStringLiteral("devices/system/cpu/present")), "0-2\n"));
        QVERIFY(writeFile(
            root.filePath(QStringLiteral("devices/system/cpu/cpu0/cpufreq/scaling_cur_freq")),
            "1000000\n"));
        QVERIFY(writeFile(
            root.filePath(QStringLiteral("devices/system/cpu/cpu2/cpufreq/scaling_cur_freq")),
            "3000000\n"));
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = cpufreqAt(loader, registry, root.path().toLocal8Bit());
        QVERIFY(monitor);
        monitor->sample();
        QCOMPARE(latest(registry, monitor->rows()[0].metric), 2.0e9F); // mean of the two
    }

    void cpufreqUnreadable()
    {
        if (!QK_HAVE_CPUFREQ) {
            QSKIP("cpufreq not built (QKRELLM_PLUGIN_CPUFREQ=OFF)");
        }
        QTemporaryDir root; // CPU list, but no frequency files at all
        QVERIFY(writeFile(root.filePath(QStringLiteral("devices/system/cpu/present")), "0-3\n"));
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = cpufreqAt(loader, registry, root.path().toLocal8Bit());
        QVERIFY(monitor);
        monitor->sample();
        QVERIFY(std::isnan(latest(registry, monitor->rows()[0].metric)));

        QTemporaryDir empty; // not even a CPU list: create() fails, reported
        QTest::ignoreMessage(QtWarningMsg,
                             "qkrellm: plugin 'cpufreq': cannot read the CPU lists in sysfs");
        QTest::ignoreMessage(QtWarningMsg, "qkrellm: plugin 'cpufreq': create() failed");
        QVERIFY(cpufreqAt(loader, registry, empty.path().toLocal8Bit()) == nullptr);
    }

    void cpufreqDoesNotAllocate()
    {
        if (!QK_HAVE_CPUFREQ) {
            QSKIP("cpufreq not built (QKRELLM_PLUGIN_CPUFREQ=OFF)");
        }
        if constexpr (!qk::test::AllocProbe::kAvailable) {
            QSKIP("allocation probe needs glibc and no AddressSanitizer");
        }
        PluginLoader loader;
        MetricRegistry registry(256);
        const auto monitor = cpufreqAt(loader, registry, kSysFixture);
        QVERIFY(monitor);
        monitor->sample();
        qk::test::AllocProbe::start();
        for (int i = 0; i < 100; ++i) {
            monitor->sample();
        }
        QCOMPARE(qk::test::AllocProbe::stop().calls, 0L);
    }

    void optionsValidated()
    {
        PluginLoader loader;
        const auto plugin = loader.load("example-hello");
        QVERIFY(plugin != nullptr);
        const auto stepOf = [&](const qk::core::PluginSettings& settings) {
            const PluginOptions options("example-hello", *plugin->descriptor, settings);
            return options.values().at(0).integer;
        };
        QCOMPARE(stepOf({}), std::int64_t{1}); // default
        QCOMPARE(stepOf({{"step", " 7 "}}), std::int64_t{7});
        QTest::ignoreMessage(QtWarningMsg, "qkrellm: plugin 'example-hello': step: invalid "
                                           "value '0'; using the default 1");
        QCOMPARE(stepOf({{"step", "0"}}), std::int64_t{1});
        QTest::ignoreMessage(QtWarningMsg, "qkrellm: plugin 'example-hello': step: invalid "
                                           "value 'abc'; using the default 1");
        QCOMPARE(stepOf({{"step", "abc"}}), std::int64_t{1});
        QCOMPARE(stepOf({{"unknown", "x"}}), std::int64_t{1}); // undeclared keys: ignored
    }

    void optionsReserved()
    {
        PluginLoader loader;
        const auto plugin = loader.load("example-hello");
        QVERIFY(plugin != nullptr);
        const auto& d = *plugin->descriptor;
        QVERIFY(!PluginOptions("p", d, {}).intervalSeconds());
        QVERIFY(PluginOptions("p", d, {}).chart());
        QCOMPARE(PluginOptions("p", d, {{"interval", "10"}}).intervalSeconds(), std::optional(10));
        for (const char* bad : {"0", "99999", "x"}) {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(
                                                   "^qkrellm: plugin 'p': interval: expected")));
            QVERIFY(!PluginOptions("p", d, {{"interval", bad}}).intervalSeconds());
        }
        QVERIFY(!PluginOptions("p", d, {{"chart", "false"}}).chart());
        QTest::ignoreMessage(QtWarningMsg, "qkrellm: plugin 'p': chart: expected true or false");
        QVERIFY(PluginOptions("p", d, {{"chart", "yes please"}}).chart());
        QTest::ignoreMessage(
            QtWarningMsg, QRegularExpression(QStringLiteral(
                              "^qkrellm: plugin 'p': chartHeight: expected 0 \\(the theme's\\)")));
        QCOMPARE(PluginOptions("p", d, {{"chartHeight", "2"}}).chartHeight(), 0);
        QCOMPARE(PluginOptions("p", d, {{"chartHeight", "12"}}).chartHeight(), 12);
        const PluginOptions labelled("p", d, {{"labels", "count=Ticks, bogus=X"}});
        QCOMPARE(labelled.labelFor("count", "Hello"), std::string("Ticks"));
        QCOMPARE(labelled.labelFor("other", "Other"), std::string("Other"));
        QTest::ignoreMessage(QtWarningMsg, "qkrellm: plugin 'p': labels: no row 'bogus'");
        labelled.checkLabels({"count"});
    }

    void brokenSchemaDropped()
    {
        PluginLoader loader;
        const auto plugin = loader.load("options");
        QVERIFY(plugin != nullptr);
        for (const char* why : {
                 "option 0 ignored: key missing",
                 "option 2 'good' ignored: key repeated",
                 "option 3 'range' ignored: min > max, or default not",
                 "option 4 'kind' ignored: unknown type",
                 "option 5 'interval' ignored: the key is the host's own",
                 "option 6 'flag' ignored: min and max must be 0 unless the type is INT",
                 "option 7 'qkColor' ignored: the key is the host's own",
                 "option 8 'huge' ignored: min and max must be within the int32 range",
             }) {
            QTest::ignoreMessage(
                QtWarningMsg,
                QRegularExpression(QStringLiteral("^qkrellm: plugin 'options': ") +
                                   QRegularExpression::escape(QLatin1StringView(why))));
        }
        const PluginOptions options("options", *plugin->descriptor, {{"good", "4"}});
        QCOMPARE(options.values().size(), std::size_t{2});
        QCOMPARE(options.values()[0].key, std::string("good"));
        QCOMPARE(options.values()[0].integer, std::int64_t{4});
        QCOMPARE(options.values()[1].key, std::string("big")); // larger struct_size: accepted
        QVERIFY(options.values()[1].boolean);
    }

    void accessorsOnlyWhileActive()
    {
        PluginLoader loader;
        const auto plugin = loader.load("example-hello");
        QVERIFY(plugin != nullptr);
        PluginOptions options("example-hello", *plugin->descriptor, {{"step", "9"}});
        qk_host_api host{};
        PluginOptions::install(host);
        std::int64_t value = 0;
        QCOMPARE(host.config_int(options.config(), "step", &value), std::int32_t{QK_ERROR});
        options.setActive(true);
        QCOMPARE(host.config_int(options.config(), "step", &value), std::int32_t{QK_OK});
        QCOMPARE(value, std::int64_t{9});
        std::int32_t flag = 0;
        QCOMPARE(host.config_bool(options.config(), "step", &flag), std::int32_t{QK_ERROR});
        QVERIFY(host.config_string(options.config(), "step") == nullptr);
        QCOMPARE(host.config_list_count(options.config(), "step"), -1);
        QCOMPARE(host.config_int(nullptr, "step", &value), std::int32_t{QK_ERROR});
        // Another thread: refused even while active.
        std::int32_t fromThread = QK_OK;
        std::thread other([&] {
            std::int64_t v = 0;
            fromThread = host.config_int(options.config(), "step", &v);
        });
        other.join();
        QCOMPARE(fromThread, std::int32_t{QK_ERROR});
    }

    void parsesLists()
    {
        const auto items = PluginOptions::parseList(" 1.1.1.1, ,192.168.0.1 = router,=x, a=");
        QCOMPARE(items.size(), std::size_t{3});
        QCOMPARE(items[0].name, std::string("1.1.1.1"));
        QCOMPARE(items[0].label, std::string());
        QCOMPARE(items[1].name, std::string("192.168.0.1"));
        QCOMPARE(items[1].label, std::string("router"));
        QCOMPARE(items[2].name, std::string("a"));
    }

    void exampleStepOption()
    {
        PluginLoader loader;
        const auto plugin = loader.load("example-hello");
        QVERIFY(plugin != nullptr);
        MetricRegistry registry(8);
        QTest::ignoreMessage(QtInfoMsg, "qkrellm: plugin 'example-hello': example-hello: created");
        const auto monitor = PluginMonitor::create(plugin, registry, kTick, {{"step", "5"}});
        QVERIFY(monitor);
        monitor->sample();
        monitor->sample();
        QCOMPARE(latest(registry, monitor->rows()[0].metric), 10.0F); // 5, then 10
    }

    void intervalOverridesPeriod()
    {
        PluginLoader loader;
        const auto plugin = loader.load("example-hello");
        QVERIFY(plugin != nullptr);
        MetricRegistry registry(8);
        QTest::ignoreMessage(QtInfoMsg, "qkrellm: plugin 'example-hello': example-hello: created");
        const auto monitor = PluginMonitor::create(plugin, registry, kTick, {{"interval", "10"}});
        QVERIFY(monitor);
        QCOMPARE(monitor->samplePeriodTicks(), 10);
    }

    void chartAndLabels()
    {
        if (!QK_HAVE_CPUFREQ) {
            QSKIP("cpufreq not built (QKRELLM_PLUGIN_CPUFREQ=OFF)");
        }
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor =
            cpufreqAt(loader, registry, kSysFixture,
                      {{"chart", "false"}, {"chartHeight", "12"}, {"labels", "p-cores=P"}});
        QVERIFY(monitor);
        QCOMPARE(monitor->rows()[0].label, std::string("P"));
        QCOMPARE(monitor->rows()[1].label, std::string("E-cores"));
        QVERIFY(!monitor->rows()[0].chart && !monitor->rows()[1].chart);
        QCOMPARE(monitor->rows()[0].chartHeight, 12);
    }

    void cpufreqMaximum()
    {
        if (!QK_HAVE_CPUFREQ) {
            QSKIP("cpufreq not built (QKRELLM_PLUGIN_CPUFREQ=OFF)");
        }
        PluginLoader loader;
        MetricRegistry registry(8);
        const auto monitor = cpufreqAt(loader, registry, kSysFixture, {{"maximum", "true"}});
        QVERIFY(monitor);
        monitor->sample();
        QCOMPARE(latest(registry, monitor->rows()[0].metric),
                 static_cast<float>(fixtureMean(0, 11, true)));
        QCOMPARE(latest(registry, monitor->rows()[1].metric),
                 static_cast<float>(fixtureMean(12, 19, true)));
    }

    void discoverListsBuiltPlugins()
    {
        if (!QK_HAVE_CPUFREQ) {
            QSKIP("cpufreq not built (QKRELLM_PLUGIN_CPUFREQ=OFF)");
        }
        const auto plugins = PluginLoader::discover();
        const auto cpufreq = std::ranges::find(plugins, std::string("cpufreq"),
                                               &qk::core::DeviceCatalog::Plugin::name);
        QVERIFY(cpufreq != plugins.end());
        QCOMPARE(cpufreq->title, std::string("CPU frequency"));
        QCOMPARE(cpufreq->options.size(), std::size_t{1});
        QCOMPARE(cpufreq->options[0].key, std::string("maximum"));
        QCOMPARE(cpufreq->options[0].type, qk::core::DeviceCatalog::PluginOption::Type::Bool);
        for (const char* broken : {"bad-version", "no-entry", "null-sample", "reserved"}) {
            QVERIFY(std::ranges::find(plugins, std::string(broken),
                                      &qk::core::DeviceCatalog::Plugin::name) == plugins.end());
        }
        QVERIFY(std::ranges::is_sorted(plugins, {}, &qk::core::DeviceCatalog::Plugin::name));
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
