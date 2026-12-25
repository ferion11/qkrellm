// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/config.h"
#include "core/devicecatalog.h"
#include "ui/preferencesdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QObject>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTableWidget>
#include <QTest>

using qk::core::Config;
using qk::core::defaultConfig;
using qk::core::DeviceCatalog;
using qk::core::PanelKind;
using qk::ui::PreferencesDialog;

namespace {

DeviceCatalog fixtureCatalog()
{
    return qk::core::discoverDevices(QK_FIXTURES_DIR "/sys/linux-6.18-x86_64-20cpu/class/hwmon",
                                     QK_FIXTURES_DIR "/proc/linux-6.18-x86_64-20cpu/proc/mounts",
                                     "/nonexistent/qk/net");
}

bool samePanel(const qk::core::PanelConfig& a, const qk::core::PanelConfig& b)
{
    if (a.enabled != b.enabled || a.chart != b.chart || a.chartHeight != b.chartHeight ||
        a.showBytes != b.showBytes || a.showTotal != b.showTotal || a.aggregate != b.aggregate ||
        a.perCpu != b.perCpu || a.fanUnit != b.fanUnit || a.percent != b.percent ||
        a.devices != b.devices || a.label != b.label) {
        return false;
    }
    for (std::size_t i = 0; i < a.devices.size(); ++i) {
        if (a.deviceLabel(i) != b.deviceLabel(i)) {
            return false;
        }
    }
    return true;
}

bool sameConfig(const Config& a, const Config& b)
{
    if (a.pluginSettings != b.pluginSettings || a.plugins.size() != b.plugins.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.plugins.size(); ++i) {
        if (a.plugins[i].name != b.plugins[i].name || a.plugins[i].after != b.plugins[i].after) {
            return false;
        }
    }
    if (a.theme != b.theme || a.font != b.font || a.fontFamily != b.fontFamily ||
        a.fontSize != b.fontSize || a.dateFormat != b.dateFormat || a.timeFormat != b.timeFormat) {
        return false;
    }
    if (a.singleInstance != b.singleInstance || a.order != b.order ||
        a.window.decorations != b.window.decorations ||
        a.window.skipTaskbar != b.window.skipTaskbar ||
        a.window.alwaysOnTop != b.window.alwaysOnTop || a.window.trayIcon != b.window.trayIcon) {
        return false;
    }
    for (std::size_t i = 0; i < a.panels.size(); ++i) {
        if (!samePanel(a.panels.at(i), b.panels.at(i))) {
            return false;
        }
    }
    return true;
}

template<typename T>
T* child(const PreferencesDialog& dialog, const char* name)
{
    auto* w = dialog.findChild<T*>(QString::fromLatin1(name));
    if (w == nullptr) {
        qFatal("no widget named %s", name);
    }
    return w;
}

/// Row of the table whose Name cell starts with `name`.
int rowOf(const QTableWidget& table, const QString& name)
{
    for (int r = 0; r < table.rowCount(); ++r) {
        if (table.item(r, 1)->text().startsWith(name)) {
            return r;
        }
    }
    return -1;
}

DeviceCatalog withCpufreq()
{
    DeviceCatalog catalog;
    catalog.plugins = {
        {
            .name = "cpufreq",
            .title = "CPU frequency",
            .description = "CPU frequency (P-cores and E-cores on hybrid CPUs)",
            .options =
                {
                    {
                        .key = "maximum",
                        .label = "Show the fastest core instead of the average",
                        .type = DeviceCatalog::PluginOption::Type::Bool,
                        .min = 0,
                        .max = 0,
                        .defaultValue = "false",
                    },
                },
        },
    };
    return catalog;
}

/// Row of the order list whose text starts with `title`.
int orderRow(const PreferencesDialog& dialog, const QString& title)
{
    auto* order = child<QListWidget>(dialog, "order");
    for (int r = 0; r < order->count(); ++r) {
        if (order->item(r)->text().startsWith(title)) {
            return r;
        }
    }
    return -1;
}

class TestPreferences final : public QObject
{
    Q_OBJECT

private slots:
    void unchangedRoundTrip()
    {
        const PreferencesDialog defaults(defaultConfig(), fixtureCatalog());
        QVERIFY(sameConfig(defaults.config(), defaultConfig()));

        const QSettings file(QStringLiteral(QK_SOURCE_DIR "/docs/examples/qkrellm-maintainer.conf"),
                             QSettings::IniFormat);
        const Config maintainer = qk::core::loadConfig(file).config;
        QVERIFY(!maintainer.panel(PanelKind::Sensors).devices.empty());
        const PreferencesDialog dialog(maintainer, fixtureCatalog());
        QVERIFY(sameConfig(dialog.config(), maintainer));
    }

    void editsOptions()
    {
        PreferencesDialog dialog(defaultConfig(), fixtureCatalog());
        child<QCheckBox>(dialog, "cpu.perCpu")->setChecked(true);
        child<QSpinBox>(dialog, "cpu.chartHeight")->setValue(10);
        child<QLineEdit>(dialog, "mem.label")->setText(QStringLiteral("RAM"));
        child<QCheckBox>(dialog, "mem.showTotal")->setChecked(false);
        child<QCheckBox>(dialog, "sensors.fanUnit")->setChecked(false);
        child<QCheckBox>(dialog, "decorations")->setChecked(false);
        child<QCheckBox>(dialog, "fs.showBytes")->setChecked(true);
        child<QCheckBox>(dialog, "fs.showTotal")->setChecked(false);
        const Config c = dialog.config();
        QVERIFY(c.panel(PanelKind::Cpu).perCpu);
        QCOMPARE(c.panel(PanelKind::Cpu).chartHeight, std::optional(10));
        QCOMPARE(c.panel(PanelKind::Mem).label, std::string("RAM"));
        QVERIFY(!c.panel(PanelKind::Mem).showTotal);
        QVERIFY(!c.panel(PanelKind::Sensors).fanUnit);
        QVERIFY(!c.window.decorations);
        QVERIFY(c.panel(PanelKind::Fs).showBytes);
        QVERIFY(!c.panel(PanelKind::Fs).showTotal);
        child<QSpinBox>(dialog, "cpu.chartHeight")->setValue(0); // back to the theme's
        QVERIFY(!dialog.config().panel(PanelKind::Cpu).chartHeight);
    }

    void orderAndEnabled()
    {
        PreferencesDialog dialog(defaultConfig(), fixtureCatalog());
        auto* order = child<QListWidget>(dialog, "order");
        const int last = order->count() - 1; // uptime
        order->setCurrentRow(last);
        child<QPushButton>(dialog, "orderUp")->click();
        const Config c = dialog.config();
        QCOMPARE(c.order.at(static_cast<std::size_t>(last - 1)), PanelKind::Uptime);
        QCOMPARE(c.order.at(static_cast<std::size_t>(last)), PanelKind::Battery);
        order->item(5)->setCheckState(Qt::Unchecked); // swap, 6th in the default order
        QVERIFY(!dialog.config().panel(PanelKind::Swap).enabled);
    }

    void deviceTable()
    {
        Config start = defaultConfig();
        start.panel(PanelKind::Sensors).devices = {"missing.hwmon99.temp1"};
        start.panel(PanelKind::Sensors).labels = {"gone"};
        PreferencesDialog dialog(start, fixtureCatalog());
        QVERIFY(!child<QCheckBox>(dialog, "sensors.automatic")->isChecked());
        auto* table = child<QTableWidget>(dialog, "sensors.devices");
        QVERIFY(table->item(0, 1)->text().contains(QStringLiteral("(not present)")));
        const int zone = rowOf(*table, QStringLiteral("acpitz"));
        QVERIFY(zone > 0);
        table->item(zone, 0)->setCheckState(Qt::Checked);
        table->item(zone, 2)->setText(QStringLiteral("zone0"));
        const Config edited = dialog.config();
        const auto& sensors = edited.panel(PanelKind::Sensors);
        const std::vector<std::string> ids{"missing.hwmon99.temp1", "acpitz.thermal_zone0.temp1"};
        QCOMPARE(sensors.devices, ids);
        QCOMPARE(sensors.deviceLabel(0), std::string_view("gone"));
        QCOMPARE(sensors.deviceLabel(1), std::string_view("zone0"));

        // Automatic: the list is ignored (empty devices).
        child<QCheckBox>(dialog, "sensors.automatic")->setChecked(true);
        QVERIFY(dialog.config().panel(PanelKind::Sensors).devices.empty());

        // Mounts: tmpfs offered; selection in table order after moving a row up.
        child<QCheckBox>(dialog, "fs.automatic")->setChecked(false);
        auto* mounts = child<QTableWidget>(dialog, "fs.devices");
        const int tmp = rowOf(*mounts, QStringLiteral("/tmp"));
        const int home = rowOf(*mounts, QStringLiteral("/home"));
        QVERIFY(tmp >= 0 && home >= 0 && home < tmp);
        mounts->item(home, 0)->setCheckState(Qt::Checked);
        mounts->item(tmp, 0)->setCheckState(Qt::Checked);
        mounts->setCurrentCell(tmp, 1);
        for (int i = home; i < tmp; ++i) {
            child<QPushButton>(dialog, "fs.up")->click();
        }
        const std::vector<std::string> points{"/tmp", "/home"};
        QCOMPARE(dialog.config().panel(PanelKind::Fs).devices, points);
    }

    void singleInstanceAndWifiPercentBoxes()
    {
        PreferencesDialog dialog(defaultConfig(), {});
        auto* single = child<QCheckBox>(dialog, "singleInstance");
        auto* percent = child<QCheckBox>(dialog, "wifi.percent");
        QVERIFY(single->isChecked() && percent->isChecked());
        single->setChecked(false);
        percent->setChecked(false);
        const Config edited = dialog.config();
        QVERIFY(!edited.singleInstance);
        QVERIFY(!edited.panel(PanelKind::Wifi).percent);
    }

    void wifiPageListsWirelessInterfaces()
    {
        DeviceCatalog catalog;
        catalog.interfaces = {"eth0", "wlan0"};
        catalog.wireless = {"wlan0"};
        PreferencesDialog dialog(defaultConfig(), catalog);
        QVERIFY(child<QCheckBox>(dialog, "wifi.automatic")->isChecked());
        auto* table = child<QTableWidget>(dialog, "wifi.devices");
        QCOMPARE(table->rowCount(), 1); // only the wireless one
        QCOMPARE(table->item(0, 1)->text(), QStringLiteral("wlan0"));
        child<QCheckBox>(dialog, "wifi.automatic")->setChecked(false);
        table->item(0, 0)->setCheckState(Qt::Checked);
        table->item(0, 2)->setText(QStringLiteral("wifi"));
        const Config edited = dialog.config();
        const auto& wifi = edited.panel(PanelKind::Wifi);
        QCOMPARE(wifi.devices, std::vector<std::string>{"wlan0"});
        QCOMPARE(wifi.deviceLabel(0), std::string_view("wifi"));
        QCOMPARE(child<QTableWidget>(dialog, "net.devices")->rowCount(), 2);
    }

    void pluginsInOrderList()
    {
        Config start = defaultConfig();
        PreferencesDialog unplaced(start, withCpufreq());
        auto* order = child<QListWidget>(unplaced, "order");
        const int last = order->count() - 1;
        QCOMPARE(orderRow(unplaced, QStringLiteral("CPU frequency")), last); // at the end
        QCOMPARE(order->item(last)->checkState(), Qt::Unchecked);
        QVERIFY(unplaced.config().plugins.empty());

        start.plugins = {{.name = "cpufreq", .after = PanelKind::Cpu}};
        PreferencesDialog placed(start, withCpufreq());
        const int cpu = orderRow(placed, QStringLiteral("CPU"));
        QCOMPARE(orderRow(placed, QStringLiteral("CPU frequency")), cpu + 1);
        QCOMPARE(child<QListWidget>(placed, "order")->item(cpu + 1)->checkState(), Qt::Checked);
        QCOMPARE(placed.config().plugins.size(), std::size_t{1});
        QCOMPARE(placed.config().plugins[0].after, std::optional(PanelKind::Cpu));
    }

    void enablingPlacesAfterItemAbove()
    {
        PreferencesDialog dialog(defaultConfig(), withCpufreq());
        auto* order = child<QListWidget>(dialog, "order");
        const int row = orderRow(dialog, QStringLiteral("CPU frequency"));
        order->item(row)->setCheckState(Qt::Checked);
        // Move it right under "Memory".
        const int mem = orderRow(dialog, QStringLiteral("Memory"));
        order->setCurrentRow(row);
        for (int i = row; i > mem + 1; --i) {
            child<QPushButton>(dialog, "orderUp")->click();
        }
        const Config c = dialog.config();
        QCOMPARE(c.plugins.size(), std::size_t{1});
        QCOMPARE(c.plugins[0].name, std::string("cpufreq"));
        QCOMPARE(c.plugins[0].after, std::optional(PanelKind::Mem));
    }

    void pluginPageWritesOnlyChanges()
    {
        Config start = defaultConfig();
        start.pluginSettings["cpufreq"] = {{"kept", "x"}};
        PreferencesDialog dialog(start, withCpufreq());
        auto* maximum = child<QCheckBox>(dialog, "plugin.cpufreq.maximum");
        QVERIFY(!maximum->isChecked());
        QCOMPARE(dialog.config().pluginSettings.at("cpufreq"),
                 (qk::core::PluginSettings{{"kept", "x"}})); // nothing changed
        maximum->setChecked(true);
        child<QSpinBox>(dialog, "plugin.cpufreq.chartHeight")->setValue(12);
        child<QLineEdit>(dialog, "plugin.cpufreq.labels")->setText(QStringLiteral("p-cores=P"));
        const qk::core::PluginSettings expected{
            {"chartHeight", "12"},
            {"kept", "x"},
            {"labels", "p-cores=P"},
            {"maximum", "true"},
        };
        QCOMPARE(dialog.config().pluginSettings.at("cpufreq"), expected);
        maximum->setChecked(false);
        QVERIFY(!dialog.config().pluginSettings.at("cpufreq").contains("maximum"));
    }

    void untouchedValuesKeptAsWritten()
    {
        DeviceCatalog catalog = withCpufreq();
        catalog.plugins.push_back({
            .name = "example-hello",
            .title = "Example: hello",
            .description = {},
            .options =
                {
                    {
                        .key = "step",
                        .label = "Count in steps of",
                        .type = DeviceCatalog::PluginOption::Type::Int,
                        .min = 1,
                        .max = 100,
                        .defaultValue = "1",
                    },
                },
        });
        Config start = defaultConfig();
        // Hand-edited, invalid for the host: it uses the defaults, and so does the page...
        start.pluginSettings["example-hello"] = {
            {"interval", "99999"},
            {"chart", "no"},
            {"step", "999"},
        };
        PreferencesDialog dialog(start, catalog);
        QCOMPARE(child<QSpinBox>(dialog, "plugin.example-hello.interval")->value(), 0);
        QVERIFY(child<QCheckBox>(dialog, "plugin.example-hello.chart")->isChecked());
        auto* step = child<QSpinBox>(dialog, "plugin.example-hello.step");
        QCOMPARE(step->value(), 1);
        // ... and OK without touching them rewrites nothing.
        QCOMPARE(dialog.config().pluginSettings.at("example-hello"),
                 start.pluginSettings.at("example-hello"));
        step->setValue(5);
        QCOMPARE(dialog.config().pluginSettings.at("example-hello").at("step"), std::string("5"));
        step->setValue(2);
        step->setValue(1); // edited back to the default: the key goes away
        QVERIFY(!dialog.config().pluginSettings.at("example-hello").contains("step"));
    }

    void missingPluginKept()
    {
        Config start = defaultConfig();
        start.plugins = {{.name = "ping", .after = PanelKind::Net}};
        start.pluginSettings["ping"] = {{"hosts", "1.1.1.1"}};
        PreferencesDialog dialog(start, DeviceCatalog{});
        QVERIFY(orderRow(dialog, QStringLiteral("ping (not found)")) >= 0);
        const Config c = dialog.config();
        QCOMPARE(c.plugins.size(), std::size_t{1});
        QCOMPARE(c.plugins[0].after, std::optional(PanelKind::Net));
        QCOMPARE(c.pluginSettings.at("ping").at("hosts"), std::string("1.1.1.1"));
    }

    void labelsCannotBreakLists()
    {
        // ',' separates list items in qkrellm.conf: a label must not contain one.
        PreferencesDialog dialog(defaultConfig(), fixtureCatalog());
        child<QCheckBox>(dialog, "fs.automatic")->setChecked(false);
        auto* mounts = child<QTableWidget>(dialog, "fs.devices");
        const int home = rowOf(*mounts, QStringLiteral("/home"));
        mounts->item(home, 0)->setCheckState(Qt::Checked);
        mounts->item(home, 2)->setText(QStringLiteral("My, home"));
        child<QLineEdit>(dialog, "mem.label")->setText(QStringLiteral("R,A,M"));
        const Config c = dialog.config();
        QCOMPARE(c.panel(PanelKind::Fs).deviceLabel(0), std::string_view("My home"));
        QCOMPARE(c.panel(PanelKind::Mem).label, std::string("RAM"));
    }

    void applySignal()
    {
        PreferencesDialog dialog(defaultConfig(), fixtureCatalog());
        QSignalSpy spy(&dialog, &PreferencesDialog::applyRequested);
        child<QCheckBox>(dialog, "alwaysOnTop")->setChecked(true);
        auto* buttons = child<QDialogButtonBox>(dialog, "buttons");
        buttons->button(QDialogButtonBox::Apply)->click();
        QCOMPARE(spy.count(), 1);
        QVERIFY(spy.at(0).at(0).value<Config>().window.alwaysOnTop);
        buttons->button(QDialogButtonBox::Cancel)->click();
        QCOMPARE(spy.count(), 1);
    }

    void themeFontClock()
    {
        PreferencesDialog dialog(defaultConfig(), fixtureCatalog());
        auto* theme = child<QComboBox>(dialog, "theme");
        theme->setCurrentIndex(theme->findData(QStringLiteral("light")));
        auto* font = child<QComboBox>(dialog, "font");
        font->setCurrentIndex(font->findData(QStringLiteral("system")));
        child<QSpinBox>(dialog, "fontSize")->setValue(12);
        child<QLineEdit>(dialog, "dateFormat")->setText(QStringLiteral("yyyy-MM-dd"));
        const Config c = dialog.config();
        QCOMPARE(c.theme, std::string("light"));
        QCOMPARE(c.font, qk::core::FontKind::System);
        QCOMPARE(c.fontSize, 12);
        QCOMPARE(c.dateFormat, std::string("yyyy-MM-dd"));
        const QString preview = child<QLabel>(dialog, "clockPreview")->text();
        QVERIFY2(preview.contains(QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"))),
                 qPrintable(preview));
    }

    void missingThemeKept()
    {
        Config start = defaultConfig();
        start.theme = "gone";
        const PreferencesDialog dialog(start, fixtureCatalog());
        QVERIFY(
            child<QComboBox>(dialog, "theme")->currentText().contains(QStringLiteral("missing")));
        QCOMPARE(dialog.config().theme, std::string("gone"));
    }
};

} // namespace

QTEST_MAIN(TestPreferences)
#include "tst_preferences.moc"
