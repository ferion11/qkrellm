// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/config.h"

#include <QDir>
#include <QFile>
#include <QObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <ranges>
#include <vector>

using qk::core::Config;
using qk::core::defaultConfig;
using qk::core::devicesKey;
using qk::core::kPanelKindCount;
using qk::core::loadConfig;
using qk::core::PanelKind;
using qk::core::panelKindFromKey;
using qk::core::panelKindKey;
using qk::core::PluginPlacement;
using qk::core::saveConfig;

namespace {

std::vector<PanelKind> defaultOrder()
{
    return {
        PanelKind::Host,    PanelKind::Clock,   PanelKind::Cpu,    PanelKind::Load, PanelKind::Mem,
        PanelKind::Swap,    PanelKind::Disk,    PanelKind::Fs,     PanelKind::Net,  PanelKind::Wifi,
        PanelKind::Sensors, PanelKind::Battery, PanelKind::Uptime,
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

bool samePanel(const qk::core::PanelConfig& a, const qk::core::PanelConfig& b)
{
    return a.enabled == b.enabled && a.chart == b.chart && a.chartHeight == b.chartHeight &&
           a.showTotal == b.showTotal && a.aggregate == b.aggregate && a.perCpu == b.perCpu &&
           a.fanUnit == b.fanUnit && a.percent == b.percent && a.showBytes == b.showBytes &&
           a.devices == b.devices && a.label == b.label &&
           std::ranges::all_of(std::views::iota(std::size_t{0}, a.devices.size()),
                               [&](std::size_t i) { return a.deviceLabel(i) == b.deviceLabel(i); });
}

bool sameConfig(const Config& a, const Config& b)
{
    if (a.plugins.size() != b.plugins.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.plugins.size(); ++i) {
        if (a.plugins[i].name != b.plugins[i].name || a.plugins[i].after != b.plugins[i].after) {
            return false;
        }
    }
    if (a.pluginSettings != b.pluginSettings) {
        return false;
    }
    if (a.singleInstance != b.singleInstance || a.order != b.order ||
        a.window.decorations != b.window.decorations ||
        a.window.skipTaskbar != b.window.skipTaskbar ||
        a.window.alwaysOnTop != b.window.alwaysOnTop || a.window.trayIcon != b.window.trayIcon) {
        return false;
    }
    for (std::size_t i = 0; i < kPanelKindCount; ++i) {
        if (!samePanel(a.panels.at(i), b.panels.at(i))) {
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

    void singleInstanceAndWifiPercent()
    {
        QVERIFY(defaultConfig().singleInstance);
        QVERIFY(defaultConfig().panel(PanelKind::Wifi).percent);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        // A 0.9.0 file has neither key: both are on.
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\n[wifi]\nenabled=true\n"));
        {
            QSettings s(path, QSettings::IniFormat);
            Config c = loadConfig(s).config;
            QVERIFY(c.singleInstance);
            QVERIFY(c.panel(PanelKind::Wifi).percent);
            c.singleInstance = false;
            c.panel(PanelKind::Wifi).percent = false;
            QVERIFY(saveConfig(c, s));
        }
        {
            QSettings s(path, QSettings::IniFormat);
            const auto load = loadConfig(s);
            QVERIFY(load.warnings.empty());
            QVERIFY(!load.config.singleInstance);
            QVERIFY(!load.config.panel(PanelKind::Wifi).percent);
        }
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\nsingleInstance=maybe\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(load.config.singleInstance);
        QCOMPARE(load.warnings, std::vector<std::string>{"singleInstance: expected true or false"});
    }

    void keysRoundTrip()
    {
        for (const PanelKind k : defaultOrder()) {
            QCOMPARE(panelKindFromKey(panelKindKey(k)), std::optional(k));
        }
        QCOMPARE(panelKindKey(PanelKind::Sensors), std::string_view("sensors"));
        QCOMPARE(panelKindKey(PanelKind::Host), std::string_view("host"));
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
        QVERIFY(readText(path).contains("configVersion=2"));
        QVERIFY(readText(path).startsWith("[General]\n")); // the section users expect
    }

    void orderIsCleanedUp()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\norder=cpu, bogus, cpu, mem\n"));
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

    void pluginsDefaultEmpty()
    {
        QVERIFY(defaultConfig().plugins.empty());
        QVERIFY(qk::core::isValidPluginName("cpufreq"));
        QVERIFY(qk::core::isValidPluginName("example-hello2"));
        QVERIFY(!qk::core::isValidPluginName(""));
        QVERIFY(!qk::core::isValidPluginName("Foo"));
        QVERIFY(!qk::core::isValidPluginName("a/b"));
        QVERIFY(!qk::core::isValidPluginName("a.b"));
    }

    void pluginPlacement()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\n"
                                "order=plugin.top, host, plugin.cpufreq, clock\n"
                                "[plugins]\nenabled=cpufreq, moon, top\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(load.warnings.empty());
        const auto& p = load.config.plugins;
        QCOMPARE(p.size(), std::size_t{3});
        QCOMPARE(p[0].name, std::string("top"));
        QVERIFY(!p[0].after);
        QCOMPARE(p[1].name, std::string("cpufreq"));
        QCOMPARE(p[1].after, std::optional(PanelKind::Host));
        QCOMPARE(p[2].name, std::string("moon")); // enabled, not in order: at the end
        QCOMPARE(p[2].after, std::optional(load.config.order.back()));
    }

    void pluginOrderWarnings()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\n"
                                "order=host, plugin.ping, plugin.Foo, plugin.cpufreq, "
                                "plugin.cpufreq\n"
                                "[plugins]\nenabled=cpufreq, Bad/name\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QCOMPARE(load.warnings.size(), std::size_t{4}); // ping, Foo, cpufreq twice, Bad/name
        QCOMPARE(load.config.plugins.size(), std::size_t{1});
        QCOMPARE(load.config.plugins[0].name, std::string("cpufreq"));
        QCOMPARE(load.config.plugins[0].after, std::optional(PanelKind::Host));
    }

    void pluginRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        Config c = defaultConfig();
        c.plugins = {
            PluginPlacement{.name = "top", .after = std::nullopt},
            PluginPlacement{.name = "cpufreq", .after = PanelKind::Host},
            PluginPlacement{.name = "moon", .after = PanelKind::Uptime},
        };
        {
            QSettings s(path, QSettings::IniFormat);
            QVERIFY(saveConfig(c, s));
        }
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(load.warnings.empty());
        QVERIFY(sameConfig(load.config, c));
        const QStringList order = s.value(QStringLiteral("order")).toStringList();
        QCOMPARE(order.mid(0, 4),
                 (QStringList{QStringLiteral("plugin.top"), QStringLiteral("host"),
                              QStringLiteral("plugin.cpufreq"), QStringLiteral("clock")}));
        QCOMPARE(order.last(), QStringLiteral("plugin.moon"));

        // No plugins: no [plugins] group is written at all.
        c.plugins.clear();
        QSettings s2(dir.filePath(QStringLiteral("r.conf")), QSettings::IniFormat);
        QVERIFY(saveConfig(c, s2));
        s2.sync();
        QVERIFY(!readText(s2.fileName()).contains("[plugins]"));
    }

    void pluginSettingsRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\n"
                                "[plugins]\nenabled=cpufreq\n"
                                "[plugin.ping]\nhosts=\"1.1.1.1, 192.168.0.1=router\"\n"
                                "interval=5\njunk=x\n"
                                "[plugin.cpufreq]\nmaximum=true\n"
                                "[plugin.Bad]\nx=1\n"));
        Config c;
        {
            QSettings s(path, QSettings::IniFormat);
            const auto load = loadConfig(s);
            c = load.config;
        }
        const qk::core::PluginSettings ping{
            {"hosts", "1.1.1.1, 192.168.0.1=router"},
            {"interval", "5"},
            {"junk", "x"},
        };
        QCOMPARE(c.pluginSettings.at("ping"), ping); // not enabled: kept anyway
        QCOMPARE(c.pluginSettings.at("cpufreq").at("maximum"), std::string("true"));
        QVERIFY(!c.pluginSettings.contains("Bad")); // not a plugin name
        const QString out = dir.filePath(QStringLiteral("out.conf"));
        {
            QSettings s(out, QSettings::IniFormat);
            QVERIFY(saveConfig(c, s));
        }
        QSettings s(out, QSettings::IniFormat);
        QVERIFY(sameConfig(loadConfig(s).config, c));
    }

    void removedPluginKeysLeaveTheFile()
    {
        // Preferences drops a key set back to its default: saving into the same file must
        // drop it there too, keep the other keys, and keep groups that are not plugins'.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\n"
                                "[plugin.cpufreq]\nmaximum=true\nkept=x\n"
                                "[plugin.ping]\ninterval=5\n"
                                "[plugin.Bad]\ny=2\n"));
        Config c;
        {
            QSettings s(path, QSettings::IniFormat);
            c = loadConfig(s).config;
        }
        c.pluginSettings["cpufreq"].erase("maximum");
        c.pluginSettings.erase("ping");
        {
            QSettings s(path, QSettings::IniFormat);
            QVERIFY(saveConfig(c, s));
        }
        QSettings s(path, QSettings::IniFormat);
        const Config back = loadConfig(s).config;
        QVERIFY(!back.pluginSettings.at("cpufreq").contains("maximum"));
        QCOMPARE(back.pluginSettings.at("cpufreq").at("kept"), std::string("x"));
        QVERIFY(!back.pluginSettings.contains("ping"));
        QCOMPARE(s.value(QStringLiteral("plugin.Bad/y")).toString(), QStringLiteral("2"));
    }

    void quotedOrderIsSplit()
    {
        // Hand-written INI often quotes values; QSettings then returns one string.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\norder=\"uptime, cpu\"\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QCOMPARE(load.config.order.at(0), PanelKind::Uptime);
        QCOMPARE(load.config.order.at(1), PanelKind::Cpu);
        QVERIFY(load.warnings.empty());
    }

    void cpuBothOffWarns()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\n[cpu]\naggregate=false\n"
                                "perCpu=false\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QCOMPARE(load.warnings.size(), std::size_t{1});
        QCOMPARE(load.warnings.front(),
                 std::string("[cpu] aggregate and perCpu are both false: no CPU chart"));
        // Not when the CPU panel is off anyway.
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\n[cpu]\nenabled=false\n"
                                "aggregate=false\nperCpu=false\n"));
        QSettings off(path, QSettings::IniFormat);
        QVERIFY(loadConfig(off).warnings.empty());
    }

    void panelOptionsRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        Config c = defaultConfig();
        auto& cpu = c.panel(PanelKind::Cpu);
        cpu.perCpu = true;
        cpu.aggregate = false;
        cpu.chartHeight = 10;
        auto& mem = c.panel(PanelKind::Mem);
        mem.showTotal = false;
        mem.chart = false;
        auto& sensors = c.panel(PanelKind::Sensors);
        sensors.fanUnit = false;
        sensors.devices = {"acpitz.thermal_zone0.temp1", "coretemp.coretemp.0.temp3"};
        c.panel(PanelKind::Fs).devices = {"/tmp", "/var/tmp/portage"};
        c.panel(PanelKind::Net).devices = {"wlan0"};
        c.panel(PanelKind::Disk).chartHeight = 15;
        {
            QSettings s(path, QSettings::IniFormat);
            QVERIFY(saveConfig(c, s));
        }
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(load.warnings.empty());
        QVERIFY(sameConfig(load.config, c));
    }

    void defaultsForNewKeys()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\norder=cpu\n[mem]\nenabled=true\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(load.warnings.empty());
        for (const auto& p : load.config.panels) {
            QVERIFY(p.chart && !p.chartHeight && p.showTotal && p.aggregate && !p.perCpu &&
                    p.fanUnit && p.devices.empty());
        }
    }

    void badChartHeights()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[cpu]\nchartHeight=abc\n[mem]\nchartHeight=0\n"
                                "[disk]\nchartHeight=9999\n[swap]\nchartHeight=4\n"
                                "[net]\nchartHeight=200\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(!load.config.panel(PanelKind::Cpu).chartHeight);
        QVERIFY(!load.config.panel(PanelKind::Mem).chartHeight);
        QVERIFY(!load.config.panel(PanelKind::Disk).chartHeight);
        QCOMPARE(load.config.panel(PanelKind::Swap).chartHeight, std::optional(4));
        QCOMPARE(load.config.panel(PanelKind::Net).chartHeight, std::optional(200));
        QCOMPARE(load.warnings.size(), std::size_t{3});
    }

    void deviceListsCleanedUp()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[fs]\nmounts=/tmp,,/tmp, /var/tmp/portage\n"
                                "[net]\ninterfaces=\"wlan0, eth0\"\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        const std::vector<std::string> mounts{"/tmp", "/var/tmp/portage"};
        QCOMPARE(load.config.panel(PanelKind::Fs).devices, mounts);
        const std::vector<std::string> itfs{"wlan0", "eth0"};
        QCOMPARE(load.config.panel(PanelKind::Net).devices, itfs);
        QCOMPARE(load.warnings.size(), std::size_t{1}); // repeated /tmp
    }

    void labelsRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        Config c = defaultConfig();
        auto& sensors = c.panel(PanelKind::Sensors);
        sensors.devices = {"acpitz.thermal_zone0.temp1", "coretemp.coretemp.0.temp2", "a.b.fan1"};
        sensors.labels = {"zone0", "P-core", ""};
        c.panel(PanelKind::Fs).devices = {"/var/tmp/portage"};
        c.panel(PanelKind::Fs).labels = {"portage"};
        c.panel(PanelKind::Mem).label = "RAM";
        {
            QSettings s(path, QSettings::IniFormat);
            QVERIFY(saveConfig(c, s));
        }
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(load.warnings.empty());
        QVERIFY(sameConfig(load.config, c));
    }

    void labelsParsed()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path,
                          "[sensors]\nshow=a.b.temp1=zone0, c.d.temp2= , e.f.fan1, a.b.temp1=x\n"
                          "[mem]\nlabel= RAM \n[clock]\nlabel=ignored\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        const auto& sensors = load.config.panel(PanelKind::Sensors);
        const std::vector<std::string> names{"a.b.temp1", "c.d.temp2", "e.f.fan1"};
        const std::vector<std::string> labels{"zone0", "", ""};
        QCOMPARE(sensors.devices, names);
        QCOMPARE(sensors.labels, labels); // always parallel to devices
        QCOMPARE(load.config.panel(PanelKind::Mem).label, std::string("RAM"));
        QVERIFY(load.config.panel(PanelKind::Clock).label.empty()); // clock has no label key
        QCOMPARE(load.warnings.size(), std::size_t{1});             // a.b.temp1 repeated
    }

    void windowRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        Config c = defaultConfig();
        c.window = {
            .decorations = false,
            .skipTaskbar = true,
            .alwaysOnTop = true,
            .trayIcon = true,
        };
        {
            QSettings s(path, QSettings::IniFormat);
            QVERIFY(saveConfig(c, s));
        }
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(load.warnings.empty());
        QVERIFY(sameConfig(load.config, c));
        QVERIFY(readText(path).contains("[Window]"));
    }

    void windowDefaults()
    {
        const auto w = defaultConfig().window;
        QVERIFY(w.decorations && !w.skipTaskbar && !w.alwaysOnTop && !w.trayIcon);
    }

    void badWindowValue()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[Window]\nalwaysOnTop=maybe\ntrayIcon=true\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(!load.config.window.alwaysOnTop);
        QVERIFY(load.config.window.trayIcon);
        QCOMPARE(load.warnings.size(), std::size_t{1});
    }

    void saveRefusesUnparsableFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        const QByteArray text = "[swap\nenabled=false\n"; // a user's typo
        QVERIFY(writeText(path, text));
        {
            QSettings s(path, QSettings::IniFormat);
            QVERIFY(!saveConfig(defaultConfig(), s));
        }
        QCOMPARE(readText(path), text);
    }

    void singleLabelledDeviceRoundTrip()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        Config c = defaultConfig();
        c.panel(PanelKind::Net).devices = {"eth0"};
        c.panel(PanelKind::Net).labels = {"My net"};
        c.panel(PanelKind::Wifi).enabled = true;
        c.panel(PanelKind::Wifi).devices = {"wlan0"};
        c.panel(PanelKind::Wifi).labels = {"wifi"};
        c.panel(PanelKind::Mem).label = "R A M";
        {
            QSettings s(path, QSettings::IniFormat);
            QVERIFY(saveConfig(c, s));
        }
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(load.warnings.empty());
        QVERIFY(sameConfig(load.config, c));
    }

    void migrationOneToTwoPutsHostFirst()
    {
        // Version 1 had no host panel: a saved order gets it at the top, where it is by
        // default, instead of after every listed panel.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=1\norder=cpu, clock, mem\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QCOMPARE(load.fileVersion, 1);
        QVERIFY(load.warnings.empty());
        QCOMPARE(load.config.order.at(0), PanelKind::Host);
        QCOMPARE(load.config.order.at(1), PanelKind::Cpu);
        QCOMPARE(load.config.order.at(2), PanelKind::Clock);
        QVERIFY(load.config.panel(PanelKind::Host).enabled);
        QCOMPARE(readText(path),
                 QByteArray("[General]\nconfigVersion=1\norder=cpu, clock, mem\n")); // read only
    }

    void hostLabel()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[host]\nlabel=lap\n"));
        QSettings s(path, QSettings::IniFormat);
        QCOMPARE(loadConfig(s).config.panel(PanelKind::Host).label, std::string("lap"));
    }

    void fsShowBytes()
    {
        QVERIFY(!defaultConfig().panel(PanelKind::Fs).showBytes);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        Config c = defaultConfig();
        c.panel(PanelKind::Fs).showBytes = true;
        c.panel(PanelKind::Fs).showTotal = false;
        {
            QSettings s(path, QSettings::IniFormat);
            QVERIFY(saveConfig(c, s));
        }
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QVERIFY(load.warnings.empty());
        QVERIFY(load.config.panel(PanelKind::Fs).showBytes);
        QVERIFY(!load.config.panel(PanelKind::Fs).showTotal);
        QVERIFY(readText(path).contains("showBytes=true"));
    }

    void clockFormats()
    {
        const Config d = defaultConfig();
        QCOMPARE(d.dateFormat, std::string("MM-dd"));
        QCOMPARE(d.timeFormat, std::string("HH:mm"));
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(
            writeText(path, "[General]\nconfigVersion=2\ndateFormat=\"ddd d MMM\"\ntimeFormat=\n"));
        QSettings s(path, QSettings::IniFormat);
        const auto load = loadConfig(s);
        QCOMPARE(load.config.dateFormat, std::string("ddd d MMM"));
        QCOMPARE(load.config.timeFormat, std::string("HH:mm")); // empty: default
        QCOMPARE(load.warnings.size(), std::size_t{1});
        Config c = defaultConfig();
        c.dateFormat = "yyyy-MM-dd";
        const QString out = dir.filePath(QStringLiteral("out.conf"));
        {
            QSettings w(out, QSettings::IniFormat);
            QVERIFY(saveConfig(c, w));
        }
        QSettings r(out, QSettings::IniFormat);
        QCOMPARE(loadConfig(r).config.dateFormat, std::string("yyyy-MM-dd"));
    }

    void themeName()
    {
        QCOMPARE(defaultConfig().theme, std::string("dark"));
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        Config c = defaultConfig();
        c.theme = "light";
        {
            QSettings s(path, QSettings::IniFormat);
            QVERIFY(saveConfig(c, s));
        }
        QSettings s(path, QSettings::IniFormat);
        QCOMPARE(loadConfig(s).config.theme, std::string("light"));
    }

    void fontOptions()
    {
        const Config d = defaultConfig();
        QCOMPARE(d.font, qk::core::FontKind::Bitmap);
        QVERIFY(d.fontFamily.empty());
        QCOMPARE(d.fontSize, 9);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("q.conf"));
        QVERIFY(writeText(path, "[General]\nconfigVersion=2\nfont=comic\nfontSize=99\n"));
        {
            QSettings s(path, QSettings::IniFormat);
            const auto load = loadConfig(s);
            QCOMPARE(load.config.font, qk::core::FontKind::Bitmap);
            QCOMPARE(load.config.fontSize, 9);
            QCOMPARE(load.warnings.size(), std::size_t{2});
        }
        Config c = defaultConfig();
        c.font = qk::core::FontKind::System;
        c.fontFamily = "DejaVu Sans";
        c.fontSize = 12;
        const QString out = dir.filePath(QStringLiteral("out.conf"));
        {
            QSettings w(out, QSettings::IniFormat);
            QVERIFY(saveConfig(c, w));
        }
        QSettings r(out, QSettings::IniFormat);
        const Config back = loadConfig(r).config;
        QCOMPARE(back.font, qk::core::FontKind::System);
        QCOMPARE(back.fontFamily, std::string("DejaVu Sans"));
        QCOMPARE(back.fontSize, 12);
    }

    void devicesKeyNames()
    {
        QCOMPARE(devicesKey(PanelKind::Net), std::string_view("interfaces"));
        QCOMPARE(devicesKey(PanelKind::Wifi), std::string_view("interfaces"));
        QCOMPARE(devicesKey(PanelKind::Fs), std::string_view("mounts"));
        QCOMPARE(devicesKey(PanelKind::Sensors), std::string_view("show"));
        QVERIFY(devicesKey(PanelKind::Cpu).empty());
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
