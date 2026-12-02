// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocprobe.h"
#include "core/metricregistry.h"
#include "core/monitors/batterymonitor.h"
#include "core/monitors/cpumonitor.h"
#include "core/monitors/diskmonitor.h"
#include "core/monitors/filesystemmonitor.h"
#include "core/monitors/hwmonmonitor.h"
#include "core/monitors/memorymonitor.h"
#include "core/monitors/netmonitor.h"
#include "core/monitors/systemmonitor.h"
#include "core/monitors/wifimonitor.h"
#include "core/sampler.h"
#include "sensors/cpuusage.h"
#include "sensors/procstat.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>
#include <cstdlib>

namespace {

using qk::core::BatteryMonitor;
using qk::core::CpuMonitor;
using qk::core::DiskMonitor;
using qk::core::FilesystemMonitor;
using qk::core::HwmonMonitor;
using qk::core::MemoryMonitor;
using qk::core::MetricRegistry;
using qk::core::MetricUnit;
using qk::core::Monitor;
using qk::core::NetMonitor;
using qk::core::Sampler;
using qk::core::SystemMonitor;
using qk::core::WifiMonitor;

QString fixtureDir()
{
    return QStringLiteral(QK_FIXTURES_DIR "/proc/linux-6.18-x86_64-20cpu/proc/");
}

QByteArray readFile(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

/// Overwrites `path` in place (same inode), as the kernel's file "changes" between reads.
bool rewrite(const QString& path, const QByteArray& content)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(content) == content.size();
}

QByteArray wireless(const QByteArray& lines)
{
    return QByteArrayLiteral(
               "Inter-| sta-|   Quality        |   Discarded packets               | Missed | WE\n"
               " face | tus | link level noise |  nwid  crypt   frag  retry   misc | beacon | "
               "22\n") +
           lines;
}

float latestOr(const MetricRegistry& registry, qk::core::MetricHandle h, float none)
{
    return registry.history(h).empty() ? none : registry.history(h).latest();
}

/// Sets a flag when destroyed.
class FlagMonitor final : public Monitor
{
public:
    explicit FlagMonitor(bool& destroyed)
        : m_destroyed(&destroyed)
    {}
    ~FlagMonitor() override { *m_destroyed = true; }
    FlagMonitor(const FlagMonitor&) = delete;
    FlagMonitor& operator=(const FlagMonitor&) = delete;
    FlagMonitor(FlagMonitor&&) = delete;
    FlagMonitor& operator=(FlagMonitor&&) = delete;
    void sample() override {}

private:
    bool* m_destroyed;
};

class CountingMonitor final : public Monitor
{
public:
    explicit CountingMonitor(int period)
        : m_period(period)
    {}
    void sample() override { ++m_samples; }
    [[nodiscard]] int periodTicks() const override { return m_period; }
    [[nodiscard]] int samples() const { return m_samples; }

private:
    int m_period;
    int m_samples = 0;
};

class TestSampling final : public QObject
{
    Q_OBJECT

private slots:
    void registryAddFindPush()
    {
        MetricRegistry registry(4);
        const auto a = registry.add({.id = "a.busy", .label = "A", .unit = MetricUnit::Fraction});
        const auto b = registry.add({.id = "b.count", .label = "B", .unit = MetricUnit::Count});
        QCOMPARE(registry.add({.id = "a.busy", .label = "A", .unit = MetricUnit::Fraction}),
                 a); // duplicate id
        QCOMPARE(registry.size(), std::size_t{2});
        QCOMPARE(registry.find("b.count").value_or(99), b);
        QVERIFY(!registry.find("missing").has_value());
        QCOMPARE(registry.info(a).label, std::string("A"));
        registry.push(a, 0.5F);
        QCOMPARE(registry.history(a).latest(), 0.5F);
        QCOMPARE(registry.history(a).capacity(), std::size_t{4});
        QVERIFY(registry.history(b).empty());
    }

    /// A metric registered again with another unit (a plugin row whose format changed on
    /// Apply) takes the new description and starts a new history; a new label alone keeps it.
    void reAddWithOtherUnitReplacesInfo()
    {
        MetricRegistry registry(4);
        const auto h = registry.add({.id = "x", .label = "X", .unit = MetricUnit::Fraction});
        registry.push(h, 0.1F);
        registry.push(h, 0.2F);
        registry.push(h, 0.3F);
        QCOMPARE(registry.add({.id = "x", .label = "Y", .unit = MetricUnit::Fraction}), h);
        QCOMPARE(registry.info(h).label, std::string("Y"));
        QCOMPARE(registry.history(h).size(), std::size_t{3});
        QCOMPARE(registry.add({.id = "x", .label = "Y", .unit = MetricUnit::Hertz}), h);
        QCOMPARE(registry.info(h).unit, MetricUnit::Hertz);
        QVERIFY(registry.history(h).empty());
        QCOMPARE(registry.size(), std::size_t{1});
    }

    void clearMonitorsDestroysThem()
    {
        Sampler sampler(std::chrono::milliseconds(1000));
        bool destroyed = false;
        sampler.addMonitor(std::make_unique<FlagMonitor>(destroyed));
        sampler.clearMonitors();
        QVERIFY(destroyed);
        int sampled = 0;
        connect(&sampler, &Sampler::sampled, this, [&sampled] { ++sampled; });
        sampler.tick(); // nothing left to sample; still reports a round
        QCOMPARE(sampled, 1);
    }

    void cpuMonitorMatchesSensorMath()
    {
        const QByteArray t0 = readFile(fixtureDir() + QStringLiteral("stat"));
        const QByteArray t1 = readFile(fixtureDir() + QStringLiteral("stat.1s"));
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("stat"));
        QVERIFY(rewrite(path, t0));

        MetricRegistry registry(8);
        CpuMonitor cpu(registry, qPrintable(path));
        QVERIFY(cpu.isValid());
        QCOMPARE(cpu.cpuCount(), std::size_t{20});
        QCOMPARE(registry.info(cpu.cpuBusy(19)).id, std::string("cpu19.busy"));
        QVERIFY(registry.history(cpu.busy()).empty()); // baseline only

        QVERIFY(rewrite(path, t1));
        cpu.sample();
        const auto a =
            qk::sensors::parseProcStat({t0.constData(), static_cast<std::size_t>(t0.size())});
        const auto b =
            qk::sensors::parseProcStat({t1.constData(), static_cast<std::size_t>(t1.size())});
        QVERIFY(a && b);
        const auto expected = qk::sensors::computeUsage(a->total, b->total);
        QCOMPARE(registry.history(cpu.busy()).latest(), expected.busy);
        QCOMPARE(registry.history(cpu.user()).latest(), expected.user);
        QCOMPARE(registry.history(cpu.system()).latest(), expected.system);
        const auto cpu7 = qk::sensors::computeUsage(a->cpus[7], b->cpus[7]);
        QCOMPARE(registry.history(cpu.cpuBusy(7)).latest(), cpu7.busy);
    }

    void cpuMonitorWithoutPerCpu()
    {
        // Per-CPU histories (~56 KiB on 20 CPUs) only when the per-CPU charts are shown.
        const QByteArray t0 = readFile(fixtureDir() + QStringLiteral("stat"));
        const QByteArray t1 = readFile(fixtureDir() + QStringLiteral("stat.1s"));
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("stat"));
        QVERIFY(rewrite(path, t0));
        MetricRegistry registry(8);
        CpuMonitor cpu(registry, qPrintable(path), false);
        QVERIFY(cpu.isValid());
        QCOMPARE(cpu.cpuCount(), std::size_t{0});
        QVERIFY(!registry.find("cpu0.busy"));
        QCOMPARE(registry.size(), std::size_t{3});
        QVERIFY(rewrite(path, t1));
        cpu.sample();
        QVERIFY(!registry.history(cpu.busy()).empty());
    }

    void cpuMonitorPerCpuUserSystem()
    {
        const QByteArray t0 = readFile(fixtureDir() + QStringLiteral("stat"));
        const QByteArray t1 = readFile(fixtureDir() + QStringLiteral("stat.1s"));
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("stat"));
        QVERIFY(rewrite(path, t0));
        MetricRegistry registry(8);
        CpuMonitor cpu(registry, qPrintable(path));
        QCOMPARE(registry.info(cpu.cpuUser(0)).id, std::string("cpu0.user"));
        QCOMPARE(registry.info(cpu.cpuSystem(19)).id, std::string("cpu19.system"));
        QVERIFY(rewrite(path, t1));
        cpu.sample();
        const auto a =
            qk::sensors::parseProcStat({t0.constData(), static_cast<std::size_t>(t0.size())});
        const auto b =
            qk::sensors::parseProcStat({t1.constData(), static_cast<std::size_t>(t1.size())});
        QVERIFY(a && b);
        for (std::size_t i = 0; i < cpu.cpuCount(); ++i) {
            const auto expected = qk::sensors::computeUsage(a->cpus.at(i), b->cpus.at(i));
            QCOMPARE(registry.history(cpu.cpuUser(i)).latest(), expected.user);
            QCOMPARE(registry.history(cpu.cpuSystem(i)).latest(), expected.system);
            QVERIFY(expected.user + expected.system <= expected.busy + 1e-6F);
        }
    }

    void cpuMonitorSurvivesMissingFile()
    {
        MetricRegistry registry(8);
        CpuMonitor cpu(registry, "/nonexistent/qkrellm/stat");
        QVERIFY(!cpu.isValid());
        QCOMPARE(cpu.cpuCount(), std::size_t{0});
        cpu.sample(); // must not crash or push
        QVERIFY(registry.history(cpu.busy()).empty());
    }

    void memoryMonitorReadsFixture()
    {
        MetricRegistry registry(8);
        const QString path = fixtureDir() + QStringLiteral("meminfo");
        MemoryMonitor mem(registry, qPrintable(path));
        QVERIFY(mem.isValid());
        QVERIFY(!mem.hasSwap()); // fixture machine has no swap
        // A level, not a rate: the first sample is pushed at construction.
        QCOMPARE(registry.history(mem.used()).size(), std::size_t{1});
        constexpr double kKiB = 1024.0;
        QCOMPARE(registry.history(mem.totalBytes()).latest(), static_cast<float>(65426260 * kKiB));
        QCOMPARE(registry.history(mem.usedBytes()).latest(),
                 static_cast<float>((65426260 - 59654248) * kKiB));
        QCOMPARE(registry.history(mem.used()).latest(),
                 static_cast<float>((65426260.0 - 59654248.0) / 65426260.0));
        QCOMPARE(registry.history(mem.cache()).latest(),
                 static_cast<float>((220368.0 + 5239956.0 + 117468.0) / 65426260.0));
        QCOMPARE(registry.history(mem.swapUsed()).latest(), 0.0F);
        QCOMPARE(registry.info(mem.swapUsed()).id, std::string("swap.used"));
        mem.sample();
        QCOMPARE(registry.history(mem.used()).size(), std::size_t{2});
    }

    void memoryMonitorDetectsSwap()
    {
        {
            MetricRegistry registry(8);
            MemoryMonitor fromFixture(registry, QK_FIXTURES_DIR
                                      "/proc/linux-6.18-x86_64-20cpu-swap/proc/meminfo");
            QVERIFY(fromFixture.isValid());
            QVERIFY(fromFixture.hasSwap());
            QCOMPARE(registry.history(fromFixture.swapTotalBytes()).latest(), 2097148.0F * 1024.0F);
        }
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("meminfo"));
        QVERIFY(rewrite(path, "MemTotal: 1000 kB\nMemAvailable: 750 kB\n"
                              "SwapTotal: 400 kB\nSwapFree: 300 kB\n"));
        MetricRegistry registry(8);
        MemoryMonitor mem(registry, qPrintable(path));
        QVERIFY(mem.isValid());
        QVERIFY(mem.hasSwap());
        QCOMPARE(registry.history(mem.used()).latest(), 0.25F);
        QCOMPARE(registry.history(mem.swapUsed()).latest(), 0.25F);
        QCOMPARE(registry.history(mem.swapTotalBytes()).latest(), 400.0F * 1024.0F);
    }

    void memoryMonitorSurvivesMissingFile()
    {
        MetricRegistry registry(8);
        MemoryMonitor mem(registry, "/nonexistent/qkrellm/meminfo");
        QVERIFY(!mem.isValid());
        QVERIFY(!mem.hasSwap());
        mem.sample(); // must not crash or push
        QVERIFY(registry.history(mem.used()).empty());
    }

    void netMonitorRatesFromFixtures()
    {
        const QByteArray t0 = readFile(fixtureDir() + QStringLiteral("net/dev"));
        const QByteArray t1 = readFile(fixtureDir() + QStringLiteral("net/dev.1s"));
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("dev"));
        // Fake /sys/class/net: only wlan0 has a device link -> eth0 (no device), lo skipped.
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("sys/wlan0/device")));
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("sys/eth0")));
        QVERIFY(rewrite(path, t0));

        MetricRegistry registry(8);
        NetMonitor net(registry, {}, qPrintable(path),
                       qPrintable(dir.filePath(QStringLiteral("sys"))));
        QVERIFY(net.isValid());
        QVERIFY(!net.readsSysfs()); // 3 interfaces > 2 x 1 shown, but no statistics files
        QCOMPARE(net.interfaces().size(), std::size_t{1});
        const auto& wlan = net.interfaces().front();
        QCOMPARE(wlan.name, std::string("wlan0"));
        QCOMPARE(registry.info(wlan.rx).id, std::string("net.wlan0.rx"));
        QCOMPARE(registry.info(wlan.total).unit, MetricUnit::BytesPerSecond);

        QVERIFY(rewrite(path, t1));
        const auto start = NetMonitor::Clock::now();
        // Elapsed time comes from the monotonic clock: 2 s since construction halves rates.
        net.sampleAt(start + std::chrono::seconds(2));
        const float rx = registry.history(wlan.rx).latest();
        const float tx = registry.history(wlan.tx).latest();
        QVERIFY(rx > 0.0F && rx <= 504.0F / 2.0F);
        QVERIFY(tx > 0.0F && tx <= 432.0F / 2.0F);
        QCOMPARE(registry.history(wlan.total).latest(), rx + tx);

        // Exactly one second later with identical counters: zero rates.
        net.sampleAt(start + std::chrono::seconds(3));
        QCOMPARE(registry.history(wlan.rx).latest(), 0.0F);

        // Counter reset (smaller values): 0, not a huge bogus rate.
        QVERIFY(rewrite(path, t0));
        net.sampleAt(start + std::chrono::seconds(4));
        QCOMPARE(registry.history(wlan.rx).latest(), 0.0F);
        QCOMPARE(registry.history(wlan.tx).latest(), 0.0F);
    }

    void netMonitorReadsSysfsStatistics()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("dev"));
        QVERIFY(rewrite(path, readFile(fixtureDir() + QStringLiteral("net/dev"))));
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("sys/wlan0/device")));
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("sys/wlan0/statistics")));
        const QString rx = dir.filePath(QStringLiteral("sys/wlan0/statistics/rx_bytes"));
        const QString tx = dir.filePath(QStringLiteral("sys/wlan0/statistics/tx_bytes"));
        QVERIFY(rewrite(rx, "1000\n") && rewrite(tx, "500\n"));

        MetricRegistry registry(8);
        NetMonitor net(registry, {}, qPrintable(path),
                       qPrintable(dir.filePath(QStringLiteral("sys"))));
        // lo, eth0, wlan0 on the host; only wlan0 shown: 3 > 2 x 1 -> sysfs.
        QVERIFY(net.readsSysfs());
        QCOMPARE(net.interfaces().size(), std::size_t{1});
        const auto& wlan = net.interfaces().front();

        QVERIFY(rewrite(rx, "3000\n") && rewrite(tx, "900\n"));
        const auto start = NetMonitor::Clock::now();
        net.sampleAt(start + std::chrono::seconds(2));
        QVERIFY(registry.history(wlan.rx).latest() > 0.0F);
        QVERIFY(registry.history(wlan.rx).latest() <= 1000.0F); // 2000 B over >= 2 s
        QVERIFY(registry.history(wlan.tx).latest() <= 200.0F);

        QVERIFY(rewrite(rx, "garbage\n")); // unreadable: 0, and a new baseline after
        net.sampleAt(start + std::chrono::seconds(3));
        QCOMPARE(registry.history(wlan.rx).latest(), 0.0F);
        QVERIFY(rewrite(rx, "9000\n"));
        net.sampleAt(start + std::chrono::seconds(4));
        QCOMPARE(registry.history(wlan.rx).latest(), 0.0F); // baseline only
        QVERIFY(rewrite(rx, "9100\n"));
        net.sampleAt(start + std::chrono::seconds(5));
        QCOMPARE(registry.history(wlan.rx).latest(), 100.0F);
    }

    void netMonitorFindsInterfacesBeyondProcNetDevLimit()
    {
        // More interfaces than parseNetDev keeps: the physical one is listed last.
        QByteArray dev = "Inter-|   Receive\n face |bytes    packets\n";
        for (std::size_t i = 0; i < 80; ++i) {
            dev += QByteArray("veth") + QByteArray::number(static_cast<qulonglong>(i)) +
                   ": 1 2 0 0 0 0 0 0 3 4 0 0 0 0 0 0\n";
        }
        dev += "eth9: 1 2 0 0 0 0 0 0 3 4 0 0 0 0 0 0\n";
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("dev"));
        QVERIFY(rewrite(path, dev));
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("sys/veth0")));
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("sys/eth9/device")));
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("sys/eth9/statistics")));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("sys/eth9/statistics/rx_bytes")), "7\n"));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("sys/eth9/statistics/tx_bytes")), "8\n"));

        MetricRegistry registry(8);
        NetMonitor net(registry, {}, qPrintable(path),
                       qPrintable(dir.filePath(QStringLiteral("sys"))));
        QCOMPARE(net.interfaces().size(), std::size_t{1});
        QCOMPARE(net.interfaces().front().name, std::string("eth9"));
        QVERIFY(net.readsSysfs());
    }

    void netMonitorExplicitInterfaces()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("dev"));
        QVERIFY(rewrite(path, readFile(fixtureDir() + QStringLiteral("net/dev"))));
        MetricRegistry registry(8);
        NetMonitor net(registry, {"wlan0", "usb0"}, qPrintable(path), "/nonexistent/qkrellm/sys");
        QCOMPARE(net.interfaces().size(), std::size_t{2});
        QCOMPARE(net.interfaces()[0].name, std::string("wlan0"));
        QCOMPARE(net.interfaces()[1].name, std::string("usb0"));
        net.sampleAt(NetMonitor::Clock::now() + std::chrono::seconds(2));
        QCOMPARE(registry.history(net.interfaces()[0].rx).size(), std::size_t{1});
        QVERIFY(registry.history(net.interfaces()[1].rx).empty()); // never seen: "--"
        QVERIFY(registry.history(net.interfaces()[1].total).empty());
    }

    void netMonitorFallsBackToVirtualInterfaces()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("dev"));
        QVERIFY(rewrite(path, readFile(fixtureDir() + QStringLiteral("net/dev"))));
        MetricRegistry registry(8);
        // No sysfs at all (e.g. a container): every interface but lo.
        NetMonitor net(registry, {}, qPrintable(path), "/nonexistent/qkrellm/sys");
        QCOMPARE(net.interfaces().size(), std::size_t{2});
        QCOMPARE(net.interfaces()[0].name, std::string("eth0"));
        QCOMPARE(net.interfaces()[1].name, std::string("wlan0"));
    }

    void wifiMonitorConfiguredInterfaces()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("wireless"));
        QVERIFY(rewrite(path, readFile(fixtureDir() + QStringLiteral("net/wireless"))));
        MetricRegistry registry(8);
        WifiMonitor wifi(registry, {"wlan0", "wlan1"}, qPrintable(path));
        QCOMPARE(wifi.rows().size(), std::size_t{2});
        QCOMPARE(wifi.rows()[0].name, std::string("wlan0"));
        QCOMPARE(registry.info(wifi.rows()[0].level).id, std::string("wifi.wlan0.level"));
        wifi.sample();
        QCOMPARE(latestOr(registry, wifi.rows()[0].level, 1.0F), -70.0F);
        QVERIFY(std::isnan(latestOr(registry, wifi.rows()[1].level, 1.0F))); // absent: "--"

        // Disconnected: listed with zeros and no '.' -> "--", not the last level.
        QVERIFY(rewrite(path, wireless(" wlan0: 0000    0     0     0        0      0      0 "
                                       "     0      0        0\n")));
        wifi.sample();
        QVERIFY(std::isnan(latestOr(registry, wifi.rows()[0].level, 1.0F)));

        // A relative (non-dBm) level is not shown either.
        QVERIFY(rewrite(path, wireless(" wlan0: 0000   40.   183.   0        0      0      0 "
                                       "     0      0        0\n")));
        wifi.sample();
        QVERIFY(std::isnan(latestOr(registry, wifi.rows()[0].level, 1.0F)));
    }

    void wifiMonitorAutomaticFollowsFirstInterface()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("wireless"));
        QVERIFY(rewrite(path, wireless("")));
        MetricRegistry registry(8);
        WifiMonitor wifi(registry, {}, qPrintable(path));
        QCOMPARE(wifi.rows().size(), std::size_t{1});
        QCOMPARE(wifi.rows()[0].name, std::string()); // none at construction
        QCOMPARE(registry.info(wifi.rows()[0].level).id, std::string("wifi.level"));
        wifi.sample();
        QVERIFY(std::isnan(latestOr(registry, wifi.rows()[0].level, 1.0F)));
        QVERIFY(rewrite(path, readFile(fixtureDir() + QStringLiteral("net/wireless"))));
        wifi.sample();
        QCOMPARE(latestOr(registry, wifi.rows()[0].level, 1.0F), -70.0F);

        WifiMonitor named(registry, {}, qPrintable(path));
        QCOMPARE(named.rows()[0].name, std::string("wlan0")); // listed at construction

        // The automatic row keeps following its interface while it is listed (its label)...
        const QByteArray idleWlan0 = " wlan0: 0000    0     0     0        0      0      0 "
                                     "     0      0        0\n";
        const QByteArray usb = " wlan1: 0000   50.  -60.  -256        0      0      0 "
                               "     0      0        0\n";
        QVERIFY(rewrite(path, wireless(idleWlan0 + usb)));
        named.sample();
        QVERIFY(std::isnan(latestOr(registry, named.rows()[0].level, 1.0F)));
        // ... and while it is gone, shows the first associated one rather than nothing.
        QVERIFY(rewrite(path, wireless(" wlan2: 0000    0     0     0        0      0      0 "
                                       "     0      0        0\n" +
                                       usb)));
        named.sample();
        QCOMPARE(latestOr(registry, named.rows()[0].level, 1.0F), -60.0F);
    }

    void wifiMonitorSurvivesMissingFileAndDoesNotAllocate()
    {
        MetricRegistry registry(8);
        WifiMonitor missing(registry, {}, "/nonexistent/qkrellm/wireless");
        missing.sample();
        QVERIFY(std::isnan(latestOr(registry, missing.rows()[0].level, 1.0F)));

        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("wireless"));
        QVERIFY(rewrite(path, readFile(fixtureDir() + QStringLiteral("net/wireless"))));
        WifiMonitor wifi(registry, {"wlan0", "wlan1"}, qPrintable(path));
        if constexpr (!qk::test::AllocProbe::kAvailable) {
            QSKIP("allocation probe needs glibc and no AddressSanitizer");
        }
        wifi.sample(); // warm-up
        qk::test::AllocProbe::start();
        for (int i = 0; i < 1000; ++i) {
            wifi.sample();
        }
        QCOMPARE(qk::test::AllocProbe::stop().calls, 0L);
    }

    void netMonitorSurvivesMissingFile()
    {
        MetricRegistry registry(8);
        NetMonitor net(registry, {}, "/nonexistent/qkrellm/dev");
        QVERIFY(!net.isValid());
        QVERIFY(net.interfaces().empty());
        net.sample(); // must not crash
        QCOMPARE(registry.size(), std::size_t{0});
    }

    /// Writes <dir>/block/<disk>/stat from the matching /proc/diskstats fixture line (the same
    /// fields without "major minor name"), as /sys/block/<disk>/stat presents them.
    static bool writeBlockStat(const QTemporaryDir& dir, const QByteArray& diskstats,
                               const char* disk)
    {
        for (const QByteArray& line : diskstats.split('\n')) {
            const QList<QByteArray> f = line.simplified().split(' ');
            if (f.size() > 3 && f[2] == disk) {
                return rewrite(
                    dir.filePath(QStringLiteral("block/%1/stat").arg(QLatin1StringView(disk))),
                    f.mid(3).join(' ') + '\n');
            }
        }
        return false;
    }

    void diskMonitorRatesFromFixtures()
    {
        const QByteArray t0 = readFile(fixtureDir() + QStringLiteral("diskstats"));
        const QByteArray t1 = readFile(fixtureDir() + QStringLiteral("diskstats.1s"));
        QTemporaryDir dir;
        // Fake /sys/block: both NVMe disks have a device; loop0 does not.
        for (const char* d : {"block/nvme0n1/device", "block/nvme1n1/device", "block/loop0"}) {
            QVERIFY(QDir(dir.path()).mkpath(QLatin1StringView(d)));
        }
        for (const char* d : {"nvme0n1", "nvme1n1", "loop0"}) {
            QVERIFY(writeBlockStat(dir, t0, d));
        }

        MetricRegistry registry(8);
        DiskMonitor disk(registry, dir.filePath(QStringLiteral("block")).toStdString());
        QCOMPARE(disk.disks().size(), std::size_t{2});
        QCOMPARE(disk.disks()[0].name, std::string("nvme0n1")); // sorted names
        QCOMPARE(registry.info(disk.disks()[1].write).id, std::string("disk.nvme1n1.write"));

        for (const char* d : {"nvme0n1", "nvme1n1"}) {
            QVERIFY(writeBlockStat(dir, t1, d));
        }
        const auto start = DiskMonitor::Clock::now();
        disk.sampleAt(start + std::chrono::seconds(1));
        // nvme1n1 wrote 3832 sectors, nvme0n1 read 256: rates <= the 1 s values (elapsed
        // time is measured from construction, so slightly more than 1 s).
        const float write = registry.history(disk.write()).latest();
        const float read = registry.history(disk.read()).latest();
        QVERIFY(write > 0.9F * 3832 * 512 && write <= 3832.0F * 512);
        QVERIFY(read > 0.9F * 256 * 512 && read <= 256.0F * 512);
        QCOMPARE(registry.history(disk.total()).latest(), read + write);
        QCOMPARE(registry.history(disk.disks()[1].write).latest(), write);

        for (const char* d : {"nvme0n1", "nvme1n1"}) {
            QVERIFY(writeBlockStat(dir, t0, d)); // counters went back: 0, not a huge rate
        }
        disk.sampleAt(start + std::chrono::seconds(2));
        QCOMPARE(registry.history(disk.total()).latest(), 0.0F);
    }

    void diskMonitorFallbackAndMissingTree()
    {
        const QByteArray t0 = readFile(fixtureDir() + QStringLiteral("diskstats"));
        QTemporaryDir dir;
        // No device links (e.g. some VMs): every /sys/block entry except loop/ram.
        for (const char* d : {"nvme0n1", "loop0", "ram0"}) {
            QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("block/%1").arg(QLatin1StringView(d))));
            QVERIFY(writeBlockStat(dir, t0, d));
        }
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("block/sdz"))); // no stat: skipped
        MetricRegistry registry(8);
        DiskMonitor disk(registry, dir.filePath(QStringLiteral("block")).toStdString());
        QCOMPARE(disk.disks().size(), std::size_t{1});
        QCOMPARE(disk.disks()[0].name, std::string("nvme0n1"));

        MetricRegistry other(8);
        DiskMonitor missing(other, "/nonexistent/qkrellm/block");
        QVERIFY(missing.disks().empty());
        missing.sample(); // must not crash or push
        QVERIFY(other.history(missing.total()).empty());
    }

    void filesystemMonitorFromFixture()
    {
        MetricRegistry registry(8);
        std::vector<std::string> asked;
        FilesystemMonitor fs(
            registry, {}, QK_FIXTURES_DIR "/proc/linux-6.18-x86_64-20cpu/proc/mounts",
            [&asked](const std::string& path) -> std::optional<qk::sensors::FsUsage> {
                asked.push_back(path);
                if (path == "/efi") {
                    return std::nullopt; // e.g. unreachable
                }
                return qk::sensors::fsUsage(1000, 750, 700, 4096);
            },
            [](const std::string&) { return true; }); // the fixture's mounts, not this host's
        QCOMPARE(fs.periodTicks(), FilesystemMonitor::kPeriodTicks);
        QCOMPARE(fs.mounts().size(), std::size_t{3});
        QCOMPARE(fs.mounts()[2].mountPoint, std::string("/home"));
        QCOMPARE(registry.info(fs.mounts()[0].used).id, std::string("fs:/.used"));
        // Sampled once at construction: 250 used of 250 + 700 available.
        QCOMPARE(registry.history(fs.mounts()[0].used).latest(), static_cast<float>(250.0 / 950.0));
        QCOMPARE(registry.history(fs.mounts()[2].totalBytes).latest(), 1000.0F * 4096);
        QVERIFY(registry.history(fs.mounts()[1].used).empty()); // statvfs failed
        fs.sample();
        QCOMPARE(registry.history(fs.mounts()[0].used).size(), std::size_t{2});
        QCOMPARE(asked.size(), std::size_t{6});

        MetricRegistry other(8);
        FilesystemMonitor none(other, {}, "/nonexistent/qkrellm/mounts");
        QVERIFY(none.mounts().empty());
        none.sample();
        QVERIFY(FilesystemMonitor::statvfs("/").has_value()); // the real one works
        QVERIFY(!FilesystemMonitor::statvfs("/nonexistent/qkrellm").has_value());
    }

    void filesystemExplicitMounts()
    {
        MetricRegistry registry(8);
        FilesystemMonitor fs(
            registry, {"/a", "/b"}, "/nonexistent/qkrellm/mounts",
            [](const std::string&) { return qk::sensors::fsUsage(1000, 750, 700, 4096); },
            [](const std::string& path) { return path == "/a"; });
        QCOMPARE(fs.mounts().size(), std::size_t{2});
        QCOMPARE(fs.mounts()[0].mountPoint, std::string("/a"));
        QCOMPARE(fs.mounts()[1].mountPoint, std::string("/b"));
        fs.sample();
        QCOMPARE(registry.history(fs.mounts()[0].used).latest(), static_cast<float>(250.0 / 950.0));
        // Not mounted: "--", never the usage of the filesystem underneath.
        QVERIFY(std::isnan(registry.history(fs.mounts()[1].used).latest()));
        QVERIFY(std::isnan(registry.history(fs.mounts()[1].usedBytes).latest()));
        QVERIFY(std::isnan(registry.history(fs.mounts()[1].totalBytes).latest()));
    }

    void realMountCheck()
    {
        QVERIFY(FilesystemMonitor::isMountPoint("/"));
        QVERIFY(FilesystemMonitor::isMountPoint("/proc"));
        QTemporaryDir dir;
        QVERIFY(!FilesystemMonitor::isMountPoint(dir.path().toStdString()));
        QVERIFY(!FilesystemMonitor::isMountPoint("/nonexistent/qkrellm"));
    }

    void mountCheckNeedsNoReadPermission()
    {
        // e.g. an ESP mounted with umask=0077, or debugfs: statvfs works without read
        // permission on the mount root, so the check must too.
        QFile mounts(QStringLiteral("/proc/self/mounts"));
        QVERIFY(mounts.open(QIODevice::ReadOnly));
        QString unreadable;
        for (const QByteArray& line : mounts.readAll().split('\n')) {
            const QList<QByteArray> f = line.split(' ');
            if (f.size() < 2) {
                continue;
            }
            const QString target = QString::fromUtf8(f[1]);
            const QFileInfo info(target);
            if (info.isDir() && !info.isReadable() && !target.contains(u'\\')) {
                unreadable = target;
                break;
            }
        }
        if (unreadable.isEmpty()) {
            QSKIP("no mount root unreadable by this user here");
        }
        QVERIFY2(FilesystemMonitor::isMountPoint(unreadable.toStdString()), qPrintable(unreadable));
    }

    void hwmonMonitorFromFixtureTree()
    {
        MetricRegistry registry(8);
        HwmonMonitor hwmon(registry, QK_FIXTURES_DIR "/sys/linux-6.18-x86_64-20cpu/class/hwmon");
        QCOMPARE(hwmon.sensors().size(), std::size_t{22});
        QCOMPARE(registry.size(), std::size_t{0}); // nothing registered until enabled

        QCOMPARE(hwmon.cpuTemperature().value_or(99), std::size_t{7}); // coretemp Package id 0
        // CPU first, then the first temperature of each other chip, then fans.
        const std::vector<std::size_t> expected{7, 0, 1, 2, 6, 4, 5};
        QCOMPARE(hwmon.defaultSelection(), expected);
        QCOMPARE(hwmon.displayName(0), std::string("acpitz"));
        QCOMPARE(hwmon.displayName(1), std::string("nvme1")); // two "nvme" chips
        QCOMPARE(hwmon.displayName(2), std::string("nvme0"));
        QCOMPARE(hwmon.displayName(7), std::string("coretemp"));

        const auto package = hwmon.enable(7);
        QVERIFY(package);
        QCOMPARE(hwmon.enable(7), package); // idempotent
        QVERIFY(!hwmon.enable(1000));
        QCOMPARE(registry.info(*package).id, std::string("hwmon.coretemp.coretemp.0.temp1"));
        QCOMPARE(registry.info(*package).unit, MetricUnit::Celsius);
        QVERIFY(registry.history(*package).empty()); // first read happens in sample()
        QCOMPARE(hwmon.periodTicksOf(7), 1);         // read every tick until timed
        QCOMPARE(hwmon.periodTicksOf(0), 0);         // not enabled

        const auto nvme = hwmon.enable(1);
        const auto fan = hwmon.enable(4);
        QVERIFY(nvme && fan);
        QCOMPARE(registry.info(*fan).id, std::string("hwmon.asus.asus-nb-wmi.fan1"));
        QCOMPARE(registry.info(*fan).unit, MetricUnit::Rpm);

        hwmon.sample();
        QCOMPARE(registry.history(*package).latest(), 31.0F); // 31000 millidegrees
        QCOMPARE(registry.history(*nvme).latest(), 42.85F);
        QCOMPARE(registry.history(*fan).latest(), 0.0F);
        QCOMPARE(hwmon.periodTicksOf(7), 1); // fixture files are plain files: fast
        hwmon.sample();
        QCOMPARE(registry.history(*package).size(), std::size_t{2});
        QCOMPARE(registry.size(), std::size_t{3});
    }

    void hwmonMonitorOnSecondMachine()
    {
        MetricRegistry registry(8);
        HwmonMonitor hwmon(registry,
                           QK_FIXTURES_DIR "/sys/linux-6.18.18-manjaro-28cpu/class/hwmon");
        QCOMPARE(hwmon.cpuTemperature().value_or(99), std::size_t{2});
        const std::vector<std::size_t> expected{2, 0, 1, 17, 20};
        QCOMPARE(hwmon.defaultSelection(), expected);
        QCOMPARE(hwmon.displayName(17), std::string("amdgpu"));

        // nvme0 reports -150 millidegrees (a drive whose sensor is not valid): kept as is.
        const auto nvme0 = hwmon.enable(0);
        const auto gpuFan = hwmon.enable(20);
        QVERIFY(nvme0 && gpuFan);
        hwmon.sample();
        QCOMPARE(registry.history(*nvme0).latest(), -0.15F);
        QCOMPARE(registry.history(*gpuFan).latest(), 0.0F);
    }

    void hwmonMonitorReadsSlowSensorsLessOften()
    {
        MetricRegistry registry(64);
        // Threshold 0: every sensor counts as very slow.
        HwmonMonitor hwmon(registry, QK_FIXTURES_DIR "/sys/linux-6.18-x86_64-20cpu/class/hwmon",
                           std::chrono::microseconds(0));
        const auto first = hwmon.enable(7);
        const auto second = hwmon.enable(8);
        QVERIFY(first && second);
        // Ticks 0, 1, 2: read every tick until timed kTimedReads times.
        for (std::size_t i = 0; i < HwmonMonitor::kTimedReads; ++i) {
            QCOMPARE(hwmon.periodTicksOf(7), 1);
            hwmon.sample();
        }
        QCOMPARE(hwmon.periodTicksOf(7), HwmonMonitor::kVerySlowPeriodTicks);
        QCOMPARE(hwmon.periodTicksOf(8), HwmonMonitor::kVerySlowPeriodTicks);

        // From tick 3 on, the two slow sensors are read on different ticks (phases 0 and 1).
        for (int tick = 3; tick < 2 * HwmonMonitor::kVerySlowPeriodTicks; ++tick) {
            const auto before = registry.history(*first).size();
            const auto beforeSecond = registry.history(*second).size();
            hwmon.sample();
            const bool readFirst = registry.history(*first).size() != before;
            const bool readSecond = registry.history(*second).size() != beforeSecond;
            QVERIFY2(!(readFirst && readSecond), qPrintable(QString::number(tick)));
            QCOMPARE(readFirst, tick % HwmonMonitor::kVerySlowPeriodTicks == 0);
            QCOMPARE(readSecond, (tick + 1) % HwmonMonitor::kVerySlowPeriodTicks == 0);
        }
        // 60 ticks: 3 timing reads each, then one more each per 30 ticks.
        QCOMPARE(registry.history(*first).size(), std::size_t{4});
        QCOMPARE(registry.history(*second).size(), std::size_t{5}); // ticks 29 and 59
    }

    void hwmonMonitorFastSensorsStayEveryTick()
    {
        MetricRegistry registry(8);
        // Fixture reads take microseconds; a 1 s threshold makes every read fast.
        HwmonMonitor hwmon(registry, QK_FIXTURES_DIR "/sys/linux-6.18-x86_64-20cpu/class/hwmon",
                           std::chrono::seconds(1));
        QVERIFY(hwmon.enable(7));
        for (std::size_t i = 0; i < 2 * HwmonMonitor::kTimedReads; ++i) {
            hwmon.sample();
        }
        QCOMPARE(hwmon.periodTicksOf(7), 1);
    }

    void hwmonSensorIds()
    {
        MetricRegistry registry(8);
        HwmonMonitor hwmon(registry, QK_FIXTURES_DIR "/sys/linux-6.18-x86_64-20cpu/class/hwmon");
        QCOMPARE(hwmon.sensorId(0), std::string("acpitz.thermal_zone0.temp1"));
        QCOMPARE(hwmon.sensorId(7), std::string("coretemp.coretemp.0.temp1"));
        QCOMPARE(hwmon.indexOfId("coretemp.coretemp.0.temp1"), std::optional<std::size_t>(7));
        const auto byId = hwmon.enableId("coretemp.coretemp.0.temp1");
        QVERIFY(byId);
        QCOMPARE(hwmon.enable(7), byId);
        QVERIFY(!hwmon.enableId("bad"));
        QVERIFY(!hwmon.enableId("a.b.volt1"));
        QVERIFY(!hwmon.enableId("a.b.temp"));
    }

    void hwmonLabelsForSharedChips()
    {
        MetricRegistry registry(8);
        HwmonMonitor hwmon(registry, QK_FIXTURES_DIR "/sys/linux-6.18-x86_64-20cpu/class/hwmon");
        QCOMPARE(hwmon.rowLabel(8, false), std::string("coretemp"));
        QCOMPARE(hwmon.rowLabel(8, true), hwmon.sensors()[8].label); // e.g. "Core 0"
        QCOMPARE(hwmon.rowLabel(4, false), std::string("cpu_fan"));  // fans: their label
    }

    void hwmonAbsentSensorAppears()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("hwmon0")));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("hwmon0/name")), "chipA\n"));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("hwmon0/temp1_input")), "30000\n"));
        MetricRegistry registry(64);
        HwmonMonitor hwmon(registry, dir.path().toStdString());
        const auto handle = hwmon.enableId("chipB.hwmon1.temp1");
        QVERIFY(handle);
        QCOMPARE(registry.info(*handle).id, std::string("hwmon.chipB.hwmon1.temp1"));
        for (int i = 0; i < HwmonMonitor::kRetryTicks; ++i) {
            hwmon.sample();
        }
        QVERIFY(registry.history(*handle).empty());
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("hwmon1")));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("hwmon1/name")), "chipB\n"));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("hwmon1/temp1_input")), "42000\n"));
        for (int i = 0; i < HwmonMonitor::kRetryTicks + 1; ++i) {
            hwmon.sample();
        }
        QVERIFY(!registry.history(*handle).empty());
        QCOMPARE(registry.history(*handle).latest(), 42.0F);
    }

    void hwmonMonitorWithoutSensors()
    {
        MetricRegistry registry(8);
        HwmonMonitor hwmon(registry, "/nonexistent/qkrellm/hwmon");
        QVERIFY(hwmon.sensors().empty());
        QVERIFY(!hwmon.cpuTemperature());
        QVERIFY(hwmon.defaultSelection().empty());
        hwmon.sample(); // must not crash
    }

    void batteryMonitorFromFixtureTree()
    {
        MetricRegistry registry(8);
        BatteryMonitor battery(registry,
                               QK_FIXTURES_DIR "/sys/linux-6.18-x86_64-20cpu/class/power_supply");
        QVERIFY(battery.hasBattery());
        // Classified from the fixture's uevent (no "type" files), but not sampled yet: the
        // first read is at the first tick, so it cannot delay startup.
        QVERIFY(registry.history(battery.charge()).empty());
        QCOMPARE(battery.periodTicks(), 1);
        battery.sample();
        QCOMPARE(battery.periodTicks(), BatteryMonitor::kPeriodTicks);
        QCOMPARE(registry.history(battery.charge()).latest(),
                 static_cast<float>(2055000.0 / 3159000.0));
        QCOMPARE(registry.history(battery.ac()).latest(), 1.0F);
        QVERIFY(std::isnan(registry.history(battery.seconds()).latest()));
        QCOMPARE(registry.history(battery.state()).latest(), 3.0F); // Idle (Not charging)
        battery.sample();
        QCOMPARE(registry.history(battery.charge()).size(), std::size_t{2});
    }

    void batteryMonitorDischargingAndWithoutBattery()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("BAT0")));
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("hidpp_battery_0")));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("BAT0/uevent")),
                        "POWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_STATUS=Discharging\n"
                        "POWER_SUPPLY_ENERGY_NOW=30000000\nPOWER_SUPPLY_ENERGY_FULL=60000000\n"
                        "POWER_SUPPLY_POWER_NOW=15000000\n"));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("hidpp_battery_0/uevent")),
                        "POWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_SCOPE=Device\n"
                        "POWER_SUPPLY_CAPACITY=5\n")); // a mouse: ignored
        MetricRegistry registry(8);
        BatteryMonitor battery(registry, dir.path().toStdString());
        QVERIFY(battery.hasBattery());
        battery.sample();
        QCOMPARE(registry.history(battery.charge()).latest(), 0.5F);
        QCOMPARE(registry.history(battery.seconds()).latest(), 2.0F * 3600.0F);
        QCOMPARE(registry.history(battery.ac()).latest(), 0.0F);

        MetricRegistry other(8);
        BatteryMonitor none(other, "/nonexistent/qkrellm/power_supply");
        QVERIFY(!none.hasBattery());
        none.sample(); // must not crash
        QVERIFY(other.history(none.charge()).empty());
        QCOMPARE(other.history(none.ac()).latest(), 0.0F);
    }

    void batteryMonitorClassifiesFromTypeAttribute()
    {
        // Real sysfs has "type" (static) and, for peripherals, "scope": classification must
        // use them, not uevent. These uevents contradict the attributes to prove it.
        QTemporaryDir dir;
        for (const char* d : {"BAT0", "hidpp_battery_0", "ACAD"}) {
            QVERIFY(QDir(dir.path()).mkpath(QLatin1StringView(d)));
        }
        QVERIFY(rewrite(dir.filePath(QStringLiteral("BAT0/type")), "Battery\n"));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("BAT0/uevent")),
                        "POWER_SUPPLY_TYPE=Mains\nPOWER_SUPPLY_CAPACITY=80\n"));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("hidpp_battery_0/type")), "Battery\n"));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("hidpp_battery_0/scope")), "Device\n"));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("hidpp_battery_0/uevent")),
                        "POWER_SUPPLY_TYPE=Battery\n"));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("ACAD/type")), "Mains\n"));
        QVERIFY(rewrite(dir.filePath(QStringLiteral("ACAD/uevent")),
                        "POWER_SUPPLY_TYPE=Mains\nPOWER_SUPPLY_ONLINE=1\n"));
        MetricRegistry registry(8);
        BatteryMonitor battery(registry, dir.path().toStdString());
        QVERIFY(battery.hasBattery());
        battery.sample();
        QCOMPARE(registry.history(battery.ac()).latest(), 1.0F);

        QTemporaryDir onlyMouse;
        QVERIFY(QDir(onlyMouse.path()).mkpath(QStringLiteral("hid")));
        QVERIFY(rewrite(onlyMouse.filePath(QStringLiteral("hid/type")), "Battery\n"));
        QVERIFY(rewrite(onlyMouse.filePath(QStringLiteral("hid/scope")), "Device\n"));
        QVERIFY(rewrite(onlyMouse.filePath(QStringLiteral("hid/uevent")),
                        "POWER_SUPPLY_TYPE=Battery\n"));
        MetricRegistry other(8);
        QVERIFY(!BatteryMonitor(other, onlyMouse.path().toStdString()).hasBattery());
    }

    void systemMonitorLoadAndUptime()
    {
        MetricRegistry registry(8);
        SystemMonitor system(registry, qPrintable(fixtureDir() + QStringLiteral("loadavg")));
        QVERIFY(system.hasLoad());
        QCOMPARE(system.periodTicks(), SystemMonitor::kPeriodTicks);
        QCOMPARE(registry.history(system.load1()).latest(), 0.63F); // read at construction
        QCOMPARE(registry.history(system.load15()).latest(), 2.27F);
        QFile uptimeFile(QStringLiteral("/proc/uptime"));
        QVERIFY(uptimeFile.open(QIODevice::ReadOnly));
        const double kernel = uptimeFile.readAll().split(' ').front().toDouble();
        QVERIFY(std::abs(static_cast<double>(registry.history(system.uptime()).latest()) - kernel) <
                5.0); // same clock as /proc/uptime
        system.sample();
        QCOMPARE(registry.history(system.load5()).size(), std::size_t{2});

        MetricRegistry other(8);
        SystemMonitor missing(other, "/nonexistent/qkrellm/loadavg");
        QVERIFY(!missing.hasLoad());
        missing.sample();
        QVERIFY(other.history(missing.load1()).empty());
        QCOMPARE(other.history(missing.uptime()).size(), std::size_t{2}); // still works
    }

    void samplerHonoursPeriodsAndSignals()
    {
        Sampler sampler(std::chrono::milliseconds(1000));
        auto every = std::make_unique<CountingMonitor>(1);
        auto third = std::make_unique<CountingMonitor>(3);
        const CountingMonitor* everyPtr = every.get();
        const CountingMonitor* thirdPtr = third.get();
        sampler.addMonitor(std::move(every));
        sampler.addMonitor(std::move(third));
        const QSignalSpy spy(&sampler, &Sampler::sampled);
        for (int i = 0; i < 7; ++i) {
            sampler.tick();
        }
        QCOMPARE(everyPtr->samples(), 7);
        QCOMPARE(thirdPtr->samples(), 2); // ticks 3 and 6
        QCOMPARE(spy.count(), 7);
        QCOMPARE(sampler.ticks(), std::uint64_t{7});
        QCOMPARE(sampler.interval(), std::chrono::milliseconds(1000));
    }

    void samplerTimerFires()
    {
        Sampler sampler(std::chrono::milliseconds(10));
        QSignalSpy spy(&sampler, &Sampler::sampled);
        sampler.start();
        QVERIFY(spy.wait(2000));
        sampler.stop();
    }

    void steadyStateSamplingDoesNotAllocate()
    {
        if constexpr (!qk::test::AllocProbe::kAvailable) {
            QSKIP("allocation probe needs glibc and no AddressSanitizer");
        }
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        auto cpu = std::make_unique<CpuMonitor>(registry, "/proc/stat"); // real kernel file
        QVERIFY(cpu->isValid());
        sampler.addMonitor(std::move(cpu));
        auto mem = std::make_unique<MemoryMonitor>(registry, "/proc/meminfo");
        QVERIFY(mem->isValid());
        sampler.addMonitor(std::move(mem));
        auto disk = std::make_unique<DiskMonitor>(registry); // real /sys/block
        sampler.addMonitor(std::move(disk));
        auto hwmon = std::make_unique<HwmonMonitor>(registry); // real /sys/class/hwmon
        for (const std::size_t i : hwmon->defaultSelection()) {
            QVERIFY(hwmon->enable(i));
        }
        sampler.addMonitor(std::move(hwmon));
        sampler.addMonitor(std::make_unique<BatteryMonitor>(registry));    // real power_supply
        sampler.addMonitor(std::make_unique<FilesystemMonitor>(registry)); // real mounts
        sampler.addMonitor(std::make_unique<SystemMonitor>(registry));     // real loadavg
        auto net = std::make_unique<NetMonitor>(registry); // real /proc/net/dev + sysfs
        QVERIFY(net->isValid());
        sampler.addMonitor(std::move(net));
        sampler.addMonitor(std::make_unique<WifiMonitor>(registry)); // real /proc/net/wireless
        int observed = 0;
        connect(&sampler, &Sampler::sampled, this, [&observed] { ++observed; });

        sampler.tick(); // warm-up: lets any lazy one-time growth happen
        qk::test::AllocProbe::start();
        for (int i = 0; i < 50; ++i) {
            sampler.tick();
        }
        const auto count = qk::test::AllocProbe::stop();
        QCOMPARE(count.calls, 0L);
        QCOMPARE(observed, 51);
        // Control: the probe sees both C++ and C allocations. The optimiser may elide a plain
        // `new int`, so call the functions explicitly and publish through volatiles.
        qk::test::AllocProbe::start();
        void* volatile cxx = ::operator new(sizeof(int));
        void* volatile c = std::malloc(3); // NOLINT(cppcoreguidelines-no-malloc)
        const auto control = qk::test::AllocProbe::stop();
        ::operator delete(cxx);
        std::free(c); // NOLINT(cppcoreguidelines-no-malloc)
        QCOMPARE(control.calls, 2L);
        // ... and allocations made inside the Qt libraries (QArrayData calls malloc there).
        qk::test::AllocProbe::start();
        const QByteArray inQt(100, 'x');
        const auto qt = qk::test::AllocProbe::stop();
        QVERIFY(qt.calls >= 1 && qt.bytes >= 100);
    }

    void steadyStateFixtureMonitorsDoNotAllocate()
    {
        // CI containers have no hwmon, battery or block devices: run those monitors on the
        // fixture trees too, with threshold 0 so every hwmon sensor goes through the slow
        // (phased, re-timed) path.
        if constexpr (!qk::test::AllocProbe::kAvailable) {
            QSKIP("allocation probe needs glibc and no AddressSanitizer");
        }
        MetricRegistry registry(256);
        Sampler sampler(std::chrono::milliseconds(1000));
        for (const char* tag : {"linux-6.18-x86_64-20cpu", "linux-6.18.18-manjaro-28cpu"}) {
            auto hwmon = std::make_unique<HwmonMonitor>(
                registry, std::string(QK_FIXTURES_DIR "/sys/") + tag + "/class/hwmon",
                std::chrono::microseconds(0));
            for (std::size_t i = 0; i < hwmon->sensors().size(); ++i) {
                QVERIFY(hwmon->enable(i));
            }
            sampler.addMonitor(std::move(hwmon));
        }
        auto battery = std::make_unique<BatteryMonitor>(
            registry, QK_FIXTURES_DIR "/sys/linux-6.18-x86_64-20cpu/class/power_supply");
        QVERIFY(battery->hasBattery());
        sampler.addMonitor(std::move(battery));

        sampler.tick(); // warm-up
        qk::test::AllocProbe::start();
        for (int i = 0; i < 2 * HwmonMonitor::kVerySlowPeriodTicks; ++i) {
            sampler.tick();
        }
        QCOMPARE(qk::test::AllocProbe::stop().calls, 0L);
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestSampling)
#include "tst_sampling.moc"
