// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/config.h"

#include <QDir>
#include <QFile>
#include <QObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <vector>

using qk::core::Config;
using qk::core::defaultConfig;
using qk::core::kPanelKindCount;
using qk::core::loadConfig;
using qk::core::PanelKind;
using qk::core::panelKindFromKey;
using qk::core::panelKindKey;
using qk::core::saveConfig;

namespace {

std::vector<PanelKind> defaultOrder()
{
    return {
        PanelKind::Clock, PanelKind::Cpu,     PanelKind::Load,    PanelKind::Mem,
        PanelKind::Swap,  PanelKind::Disk,    PanelKind::Fs,      PanelKind::Net,
        PanelKind::Wifi,  PanelKind::Sensors, PanelKind::Battery, PanelKind::Uptime,
    };
}

bool writeText(const QString& path, const QByteArray& text)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(text) == text.size();
}

QByteArray readText(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool sameConfig(const Config& a, const Config& b)
{
    if (a.order != b.order) {
        return false;
    }
    for (std::size_t i = 0; i < kPanelKindCount; ++i) {
        if (a.panels.at(i).enabled != b.panels.at(i).enabled) {
            return false;
        }
    }
    return true;
}

class TestConfig final : public QObject
{
    Q_OBJECT

private slots:
    void defaultsMatchTodaysLayout()
    {
        const Config c = defaultConfig();
        QCOMPARE(c.order, defaultOrder());
        for (const PanelKind k : defaultOrder()) {
            QCOMPARE(c.panel(k).enabled, k != PanelKind::Wifi);
        }
    }

    void keysRoundTrip()
    {
        for (const PanelKind k : defaultOrder()) {
            QCOMPARE(panelKindFromKey(panelKindKey(k)), std::optional(k));
        }
        QCOMPARE(panelKindKey(PanelKind::Sensors), std::string_view("sensors"));
        QVERIFY(!panelKindFromKey("CPU"));
        QVERIFY(!panelKindFromKey("bogus"));
        QVERIFY(!panelKindFromKey(""));
    }

    void absentFileGivesDefaults()
    {
        QTemporaryDir dir;
        QSettings s(dir.filePath(QStringLiteral("missing.conf")), QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(sameConfig(load.config, defaultConfig()));
        QVERIFY(load.warnings.empty());
        QCOMPARE(load.fileVersion, 0);
        QVERIFY(!load.newerThanSupported);
    }

    void saveThenLoadRoundTrips()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        Config c = defaultConfig();
        std::ranges::rotate(c.order, c.order.end() - 1); // uptime first
        c.panel(PanelKind::Swap).enabled = false;
        {
            QSettings s(path, QSettings::IniFormat);
            QVERIFY(saveConfig(c, s));
        }
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(load.warnings.empty());
        QVERIFY(sameConfig(load.config, c));
        QCOMPARE(load.config.order.front(), PanelKind::Uptime);
        QCOMPARE(load.fileVersion, Config::kVersion);
        QVERIFY(readText(path).contains("configVersion=1"));
        QVERIFY(readText(path).startsWith("[General]\n")); // the section users expect
    }

    void orderIsCleanedUp()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=1\norder=cpu, bogus, cpu, mem\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        std::vector<PanelKind> expected{PanelKind::Cpu, PanelKind::Mem};
        for (const PanelKind k : defaultOrder()) {
            if (k != PanelKind::Cpu && k != PanelKind::Mem) {
                expected.push_back(k);
            }
        }
        QCOMPARE(load.config.order, expected);
        QCOMPARE(load.warnings.size(), std::size_t{2}); // unknown "bogus", duplicate "cpu"
    }

    void quotedOrderIsSplit()
    {
        // Hand-written INI often quotes values; QSettings then returns one string.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\norder=\"uptime, cpu\"\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QCOMPARE(load.config.order.at(0), PanelKind::Uptime);
        QCOMPARE(load.config.order.at(1), PanelKind::Cpu);
        QVERIFY(load.warnings.empty());
    }

    void badBooleansFallBack()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=1\n"
                                "[cpu]\nenabled=yes\n"
                                "[mem]\nenabled=\n"
                                "[swap]\nenabled=FALSE\n"
                                "[disk]\nenabled=0\n"
                                "[net]\nenabled=1\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(load.config.panel(PanelKind::Cpu).enabled);
        QVERIFY(load.config.panel(PanelKind::Mem).enabled);
        QVERIFY(!load.config.panel(PanelKind::Swap).enabled);
        QVERIFY(!load.config.panel(PanelKind::Disk).enabled);
        QVERIFY(load.config.panel(PanelKind::Net).enabled);
        QCOMPARE(load.warnings.size(), std::size_t{2});
    }

    void newerVersionIsReadNotWritten()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        const QByteArray text = "[General]\nconfigVersion=99\nfuture=1\n[cpu]\nenabled=false\n";
        QVERIFY(writeText(path, text));
        {
            QSettings s(path, QSettings::IniFormat);
            const auto load = loadConfig(s);
            QVERIFY(load.newerThanSupported);
            QCOMPARE(load.fileVersion, 99);
            QVERIFY(!load.config.panel(PanelKind::Cpu).enabled);
            QVERIFY(!saveConfig(defaultConfig(), s));
        }
        QCOMPARE(readText(path), text);
    }

    void unreadablePathGivesDefaults()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("q.conf")));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(sameConfig(load.config, defaultConfig()));
        QVERIFY(!load.warnings.empty());
    }

    void migrationsRunFromFileVersion()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[load]\nenabled=false\n")); // no configVersion key
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QCOMPARE(load.fileVersion, 1);
        QVERIFY(!load.config.panel(PanelKind::Load).enabled);
        QVERIFY(load.warnings.empty());
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestConfig)
#include "tst_config.moc"
