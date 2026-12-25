// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/config.h"

#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>
#include <charconv>
#include <utility>

namespace qk::core {

namespace {

constexpr std::array<std::string_view, kPanelKindCount> kKeys{
    "host", "clock", "cpu",  "load",    "mem",     "swap",   "disk",
    "fs",   "net",   "wifi", "sensors", "battery", "uptime",
};

// QSettings maps the INI [General] section to top-level keys.
constexpr auto kVersionKey = "configVersion";
constexpr auto kOrderKey = "order";
constexpr auto kPluginsKey = "plugins/enabled";
constexpr std::string_view kPluginPrefix = "plugin.";
constexpr auto kDateFormatKey = "dateFormat";
constexpr auto kTimeFormatKey = "timeFormat";
constexpr auto kThemeKey = "theme";
constexpr auto kFontKey = "font";
constexpr auto kFontFamilyKey = "fontFamily";
constexpr auto kFontSizeKey = "fontSize";
constexpr auto kSingleInstanceKey = "singleInstance";

std::size_t indexOf(PanelKind kind)
{
    return static_cast<std::size_t>(kind);
}

QString latin1(std::string_view text)
{
    return QString::fromLatin1(text.data(), static_cast<qsizetype>(text.size()));
}

/// "Section/key" of `kind`.
QString sectionKey(PanelKind kind, std::string_view key)
{
    return latin1(panelKindKey(kind)) + u'/' + latin1(key);
}

/// Which options each kind has in the file.
constexpr unsigned kAlways = 0U; ///< every kind (enabled)
constexpr unsigned kChart = 1U << 0U;
constexpr unsigned kChartHeight = 1U << 1U;
constexpr unsigned kShowTotal = 1U << 2U;
constexpr unsigned kAggregate = 1U << 3U;
constexpr unsigned kPerCpu = 1U << 4U;
constexpr unsigned kFanUnit = 1U << 5U;
constexpr unsigned kLabel = 1U << 6U;
constexpr unsigned kShowBytes = 1U << 7U;
constexpr unsigned kPercent = 1U << 8U;

unsigned optionsOf(PanelKind kind)
{
    constexpr unsigned kCharts = kChart | kChartHeight;
    switch (kind) {
    case PanelKind::Cpu:
        return kCharts | kAggregate | kPerCpu | kLabel;
    case PanelKind::Mem:
    case PanelKind::Swap:
        return kCharts | kShowTotal | kLabel;
    case PanelKind::Disk:
        return kCharts | kLabel;
    case PanelKind::Net:
        return kCharts;
    case PanelKind::Fs:
        return kShowBytes | kShowTotal;
    case PanelKind::Host:
    case PanelKind::Load:
    case PanelKind::Uptime:
        return kLabel;
    case PanelKind::Sensors:
        return kCharts | kFanUnit;
    case PanelKind::Wifi:
        return kPercent;
    default:
        return 0U;
    }
}

/// The boolean options and their PanelConfig members.
struct BoolOption
{
    unsigned option = kAlways;
    std::string_view key;
    bool PanelConfig::* member = nullptr;
};
constexpr std::array<BoolOption, 8> kBoolOptions{
    {
        {.option = kChart, .key = "chart", .member = &PanelConfig::chart},
        {.option = kShowTotal, .key = "showTotal", .member = &PanelConfig::showTotal},
        {.option = kShowBytes, .key = "showBytes", .member = &PanelConfig::showBytes},
        {.option = kAggregate, .key = "aggregate", .member = &PanelConfig::aggregate},
        {.option = kPerCpu, .key = "perCpu", .member = &PanelConfig::perCpu},
        {.option = kFanUnit, .key = "fanUnit", .member = &PanelConfig::fanUnit},
        {.option = kPercent, .key = "percent", .member = &PanelConfig::percent},
        {.option = kAlways, .key = "enabled", .member = &PanelConfig::enabled},
    },
};

/// Every key of the file ("Section/key" -> value). Migrations rewrite this copy, never the
/// file: only saveConfig() writes.
using Values = QVariantMap;
/// One step: rewrites keys of version N into version N + 1.
using Migration = void (*)(Values&);

std::optional<bool> parseBool(const QString& text)
{
    const QString t = text.trimmed().toLower();
    if (t == u"true" || t == u"1") {
        return true;
    }
    if (t == u"false" || t == u"0") {
        return false;
    }
    return std::nullopt;
}

/// A comma list: QSettings gives a QStringList, or one QString when the value was quoted
/// ("cpu, mem") or has a single item. Items are trimmed; empty ones are dropped.
QStringList readList(const QVariant& value)
{
    QStringList items = value.toStringList();
    if (items.size() == 1) {
        items = items.front().split(u',');
    }
    QStringList out;
    for (const QString& item : std::as_const(items)) {
        if (const QString t = item.trimmed(); !t.isEmpty()) {
            out.append(t);
        }
    }
    return out;
}

/// 1 -> 2: the host panel is new and belongs at the top; an explicit order from version 1
/// would otherwise get it after everything listed.
void migrateAddHost(Values& values)
{
    if (!values.contains(kOrderKey)) {
        return; // default order: host is already first
    }
    QStringList order = readList(values.value(kOrderKey));
    if (!order.contains(QStringLiteral("host"))) {
        order.prepend(QStringLiteral("host"));
    }
    values.insert(kOrderKey, order);
}

/// migrations[N - 1] upgrades version N to N + 1.
constexpr std::array<Migration, Config::kVersion - 1> kMigrations{&migrateAddHost};

/// [plugins] enabled: valid names, each once, in file order.
std::vector<std::string> readEnabledPlugins(const Values& values,
                                            std::vector<std::string>& warnings)
{
    std::vector<std::string> enabled;
    const QStringList items = readList(values.value(kPluginsKey));
    for (const QString& item : items) {
        std::string name = item.toStdString();
        if (!isValidPluginName(name)) {
            warnings.push_back("plugins/enabled: invalid plugin name '" + name + "'");
        } else if (std::ranges::find(enabled, name) == enabled.end()) {
            enabled.push_back(std::move(name));
        }
    }
    return enabled;
}

/// Built-in kinds of `order`; `plugin.<name>` entries of enabled plugins go to `plugins`,
/// placed after the kind listed before them.
std::vector<PanelKind> readOrder(const Values& values, const std::vector<std::string>& enabled,
                                 std::vector<PluginPlacement>& plugins,
                                 std::vector<std::string>& warnings)
{
    std::vector<PanelKind> order;
    if (values.contains(kOrderKey)) {
        const QStringList items = readList(values.value(kOrderKey));
        for (const QString& item : items) {
            const QByteArray name = item.toLatin1();
            if (name.startsWith(kPluginPrefix.data())) {
                const std::string plugin = name.mid(kPluginPrefix.size()).toStdString();
                const auto placed = [&](const PluginPlacement& p) { return p.name == plugin; };
                if (std::ranges::find(enabled, plugin) == enabled.end()) {
                    warnings.push_back("plugin '" + plugin + "' in order is not enabled");
                } else if (std::ranges::any_of(plugins, placed)) {
                    warnings.push_back("plugin '" + plugin + "' repeated in order");
                } else {
                    plugins.push_back({
                        .name = plugin,
                        .after = order.empty() ? std::nullopt : std::optional(order.back()),
                    });
                }
                continue;
            }
            const auto kind = panelKindFromKey(
                std::string_view(name.constData(), static_cast<std::size_t>(name.size())));
            if (!kind) {
                warnings.push_back("unknown panel '" + name.toStdString() + "' in order");
            } else if (std::ranges::find(order, *kind) != order.end()) {
                warnings.push_back("panel '" + name.toStdString() + "' repeated in order");
            } else {
                order.push_back(*kind);
            }
        }
    }
    // Kinds the list leaves out (or new ones from a later version) keep their default
    // relative order, after the listed ones.
    for (const PanelKind kind : defaultConfig().order) {
        if (std::ranges::find(order, kind) == order.end()) {
            order.push_back(kind);
        }
    }
    return order;
}

void readPanel(const Values& values, PanelKind kind, PanelConfig& panel,
               std::vector<std::string>& warnings)
{
    const unsigned options = optionsOf(kind);
    for (const BoolOption& o : kBoolOptions) {
        const QString key = sectionKey(kind, o.key);
        if ((o.option != kAlways && (options & o.option) == 0) || !values.contains(key)) {
            continue;
        }
        if (const auto value = parseBool(values.value(key).toString())) {
            panel.*o.member = *value;
        } else {
            warnings.push_back(key.toStdString() + ": expected true or false");
        }
    }
    if ((options & kChartHeight) != 0) {
        const QString key = sectionKey(kind, "chartHeight");
        if (values.contains(key)) {
            bool ok = false;
            const int height = values.value(key).toString().trimmed().toInt(&ok);
            if (ok && height >= kMinChartHeight && height <= kMaxChartHeight) {
                panel.chartHeight = height;
            } else {
                warnings.push_back(key.toStdString() + ": expected " +
                                   std::to_string(kMinChartHeight) + ".." +
                                   std::to_string(kMaxChartHeight));
            }
        }
    }
    if ((options & kLabel) != 0) {
        panel.label = values.value(sectionKey(kind, "label")).toString().trimmed().toStdString();
    }
    if (const std::string_view listKey = devicesKey(kind); !listKey.empty()) {
        const QString key = sectionKey(kind, listKey);
        const QStringList items = readList(values.value(key));
        for (const QString& item : items) {
            // "name=label": the first '=' separates them; an empty label is the default.
            const qsizetype eq = item.indexOf(u'=');
            std::string name = item.left(eq).trimmed().toStdString();
            std::string label = eq < 0 ? std::string() : item.mid(eq + 1).trimmed().toStdString();
            if (name.empty()) {
                continue;
            }
            if (std::ranges::find(panel.devices, name) != panel.devices.end()) {
                warnings.push_back(key.toStdString() + ": '" + name + "' repeated");
            } else {
                panel.devices.push_back(std::move(name));
                panel.labels.push_back(std::move(label));
            }
        }
    }
}

/// [Window] booleans and their WindowConfig members.
struct WindowOption
{
    std::string_view key;
    bool WindowConfig::* member = nullptr;
};
constexpr std::array<WindowOption, 4> kWindowOptions{
    {
        {.key = "decorations", .member = &WindowConfig::decorations},
        {.key = "skipTaskbar", .member = &WindowConfig::skipTaskbar},
        {.key = "alwaysOnTop", .member = &WindowConfig::alwaysOnTop},
        {.key = "trayIcon", .member = &WindowConfig::trayIcon},
    },
};

QString windowKey(std::string_view key)
{
    return QStringLiteral("Window/") + latin1(key);
}

void readWindow(const Values& values, WindowConfig& window, std::vector<std::string>& warnings)
{
    for (const WindowOption& o : kWindowOptions) {
        const QString key = windowKey(o.key);
        if (!values.contains(key)) {
            continue;
        }
        if (const auto value = parseBool(values.value(key).toString())) {
            window.*o.member = *value;
        } else {
            warnings.push_back(key.toStdString() + ": expected true or false");
        }
    }
}

void writePanel(QSettings& settings, PanelKind kind, const PanelConfig& panel)
{
    const unsigned options = optionsOf(kind);
    for (const BoolOption& o : kBoolOptions) {
        if (o.option == kAlways || (options & o.option) != 0) {
            settings.setValue(sectionKey(kind, o.key), panel.*o.member);
        }
    }
    if ((options & kChartHeight) != 0) {
        const QString key = sectionKey(kind, "chartHeight");
        if (panel.chartHeight) {
            settings.setValue(key, *panel.chartHeight);
        } else {
            settings.remove(key);
        }
    }
    if ((options & kLabel) != 0) {
        const QString key = sectionKey(kind, "label");
        if (panel.label.empty()) {
            settings.remove(key);
        } else {
            settings.setValue(key, QString::fromStdString(panel.label));
        }
    }
    if (const std::string_view listKey = devicesKey(kind); !listKey.empty()) {
        const QString key = sectionKey(kind, listKey);
        if (panel.devices.empty()) {
            settings.remove(key);
        } else {
            QStringList list;
            for (std::size_t i = 0; i < panel.devices.size(); ++i) {
                QString item = QString::fromStdString(panel.devices[i]);
                if (const std::string_view label = panel.deviceLabel(i); !label.empty()) {
                    item += u'=' +
                            QString::fromUtf8(label.data(), static_cast<qsizetype>(label.size()));
                }
                list.append(item);
            }
            settings.setValue(key, list);
        }
    }
}

} // namespace

std::optional<bool> parseSettingBool(std::string_view text)
{
    return parseBool(QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())));
}

std::optional<std::int64_t> parseSettingInt(std::string_view text)
{
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view t = text.substr(first, text.find_last_not_of(" \t") - first + 1);
    std::int64_t value = 0;
    const char* begin = t.data();
    const char* end = begin + t.size(); // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    const auto [ptr, ec] = std::from_chars(begin, end, value);
    if (ec != std::errc() || ptr != end) {
        return std::nullopt;
    }
    return value;
}

bool isValidPluginName(std::string_view name)
{
    return !name.empty() && std::ranges::all_of(name, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    });
}

std::string_view devicesKey(PanelKind kind)
{
    switch (kind) {
    case PanelKind::Net:
    case PanelKind::Wifi:
        return "interfaces";
    case PanelKind::Fs:
        return "mounts";
    case PanelKind::Sensors:
        return "show";
    default:
        return {};
    }
}

std::string_view panelKindKey(PanelKind kind)
{
    return kKeys.at(indexOf(kind));
}

std::optional<PanelKind> panelKindFromKey(std::string_view key)
{
    for (std::size_t i = 0; i < kKeys.size(); ++i) {
        if (kKeys.at(i) == key) {
            return static_cast<PanelKind>(i);
        }
    }
    return std::nullopt;
}

PanelConfig& Config::panel(PanelKind kind)
{
    return panels.at(indexOf(kind));
}

const PanelConfig& Config::panel(PanelKind kind) const
{
    return panels.at(indexOf(kind));
}

Config defaultConfig()
{
    Config config;
    for (std::size_t i = 0; i < kPanelKindCount; ++i) {
        config.order.push_back(static_cast<PanelKind>(i));
    }
    config.panel(PanelKind::Wifi).enabled = false;
    return config;
}

ConfigLoad loadConfig(const QSettings& settings)
{
    ConfigLoad load;
    load.config = defaultConfig();
    const QFileInfo file(settings.fileName());
    if (file.exists() && (!file.isFile() || !file.isReadable())) {
        load.warnings.push_back("cannot read " + settings.fileName().toStdString() +
                                "; using defaults");
        return load;
    }
    if (settings.status() != QSettings::NoError) {
        load.warnings.push_back("cannot parse " + settings.fileName().toStdString() +
                                "; using defaults");
        return load;
    }
    Values values;
    const QStringList keys = settings.allKeys();
    for (const QString& key : keys) {
        values.insert(key, settings.value(key));
    }
    if (values.isEmpty()) {
        return load; // no file, or an empty one: defaults
    }

    if (values.contains(kVersionKey)) {
        bool ok = false;
        const int version = values.value(kVersionKey).toInt(&ok);
        if (ok && version >= 1) {
            load.fileVersion = version;
        } else {
            load.warnings.emplace_back("invalid configVersion; assuming 1");
            load.fileVersion = 1;
        }
    } else {
        load.fileVersion = 1; // written by hand, or by the first release
    }
    load.newerThanSupported = load.fileVersion > Config::kVersion;
    for (int v = load.fileVersion; v < Config::kVersion; ++v) {
        kMigrations.at(static_cast<std::size_t>(v - 1))(values);
    }

    const std::vector<std::string> enabled = readEnabledPlugins(values, load.warnings);
    load.config.order = readOrder(values, enabled, load.config.plugins, load.warnings);
    for (const std::string& name : enabled) { // enabled but not placed: at the end
        if (std::ranges::none_of(load.config.plugins,
                                 [&](const PluginPlacement& p) { return p.name == name; })) {
            load.config.plugins.push_back({.name = name, .after = load.config.order.back()});
        }
    }
    // [plugin.<name>] sections: raw text, validated against the plugin's options later.
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        const QString& key = it.key();
        const qsizetype slash = key.indexOf(u'/');
        if (!key.startsWith(latin1(kPluginPrefix)) || slash < 0) {
            continue;
        }
        constexpr auto kPrefix = static_cast<qsizetype>(kPluginPrefix.size());
        const std::string name = key.mid(kPrefix, slash - kPrefix).toStdString();
        if (!isValidPluginName(name)) {
            continue;
        }
        load.config.pluginSettings[name][key.mid(slash + 1).toStdString()] =
            it.value().toStringList().join(QStringLiteral(", ")).toStdString();
    }
    const auto readFormat = [&](const char* key, std::string& out) {
        if (!values.contains(key)) {
            return;
        }
        const QString text = values.value(key).toStringList().join(u", ");
        if (text.trimmed().isEmpty()) {
            load.warnings.push_back(std::string(key) + ": empty; using the default");
        } else {
            out = text.toStdString();
        }
    };
    readFormat(kDateFormatKey, load.config.dateFormat);
    readFormat(kTimeFormatKey, load.config.timeFormat);
    if (values.contains(kFontKey)) {
        const QString font = values.value(kFontKey).toString().trimmed().toLower();
        if (font == u"system") {
            load.config.font = FontKind::System;
        } else if (font != u"bitmap") {
            load.warnings.emplace_back("font: expected bitmap or system");
        }
    }
    load.config.fontFamily = values.value(kFontFamilyKey).toString().trimmed().toStdString();
    if (values.contains(kFontSizeKey)) {
        bool ok = false;
        const int size = values.value(kFontSizeKey).toString().trimmed().toInt(&ok);
        if (ok && size >= kMinFontSize && size <= kMaxFontSize) {
            load.config.fontSize = size;
        } else {
            load.warnings.push_back("fontSize: expected " + std::to_string(kMinFontSize) + ".." +
                                    std::to_string(kMaxFontSize));
        }
    }
    if (values.contains(kSingleInstanceKey)) {
        if (const auto value = parseBool(values.value(kSingleInstanceKey).toString())) {
            load.config.singleInstance = *value;
        } else {
            load.warnings.emplace_back("singleInstance: expected true or false");
        }
    }
    if (values.contains(kThemeKey)) {
        const QString theme = values.value(kThemeKey).toString().trimmed();
        if (!theme.isEmpty()) {
            load.config.theme = theme.toStdString(); // checked when loaded (ui::themeNamed)
        }
    }
    for (std::size_t i = 0; i < kPanelKindCount; ++i) {
        const auto kind = static_cast<PanelKind>(i);
        readPanel(values, kind, load.config.panel(kind), load.warnings);
    }
    readWindow(values, load.config.window, load.warnings);
    const PanelConfig& cpu = load.config.panel(PanelKind::Cpu);
    if (cpu.enabled && !cpu.aggregate && !cpu.perCpu) {
        load.warnings.emplace_back("[cpu] aggregate and perCpu are both false: no CPU chart");
    }
    return load;
}

bool saveConfig(const Config& config, QSettings& settings)
{
    if (settings.value(kVersionKey).toInt() > Config::kVersion) {
        return false; // written by a newer qkrellm: never overwrite
    }
    if (QFileInfo::exists(settings.fileName()) && settings.status() == QSettings::FormatError) {
        return false; // the user's file has a syntax error: do not replace it with ours
    }
    settings.setValue(kVersionKey, Config::kVersion);
    QStringList order;
    QStringList enabled;
    const auto appendPlugins = [&](std::optional<PanelKind> after) {
        for (const PluginPlacement& p : config.plugins) {
            if (p.after == after) {
                order.append(latin1(kPluginPrefix) + QString::fromStdString(p.name));
                enabled.append(QString::fromStdString(p.name));
            }
        }
    };
    appendPlugins(std::nullopt);
    for (const PanelKind kind : config.order) {
        order.append(latin1(panelKindKey(kind)));
        appendPlugins(kind);
    }
    settings.setValue(kOrderKey, order);
    if (enabled.isEmpty()) {
        settings.remove(kPluginsKey); // other keys of [plugins] are kept, like elsewhere
    } else {
        settings.setValue(kPluginsKey, enabled);
    }
    // The map holds every [plugin.<name>] key read from the file: rewrite those groups whole,
    // so a key removed in the preferences (back to its default) is removed from the file.
    const QStringList groups = settings.childGroups();
    for (const QString& group : groups) {
        if (group.startsWith(latin1(kPluginPrefix)) &&
            isValidPluginName(
                group.mid(static_cast<qsizetype>(kPluginPrefix.size())).toStdString())) {
            settings.remove(group);
        }
    }
    for (const auto& [name, keys] : config.pluginSettings) {
        for (const auto& [key, text] : keys) {
            settings.setValue(latin1(kPluginPrefix) + QString::fromStdString(name) + u'/' +
                                  QString::fromStdString(key),
                              QString::fromStdString(text));
        }
    }
    settings.setValue(kDateFormatKey, QString::fromStdString(config.dateFormat));
    settings.setValue(kTimeFormatKey, QString::fromStdString(config.timeFormat));
    settings.setValue(kThemeKey, QString::fromStdString(config.theme));
    settings.setValue(kFontKey, config.font == FontKind::System ? QStringLiteral("system")
                                                                : QStringLiteral("bitmap"));
    settings.setValue(kFontFamilyKey, QString::fromStdString(config.fontFamily));
    settings.setValue(kFontSizeKey, config.fontSize);
    settings.setValue(kSingleInstanceKey, config.singleInstance);
    for (std::size_t i = 0; i < kPanelKindCount; ++i) {
        const auto kind = static_cast<PanelKind>(i);
        writePanel(settings, kind, config.panel(kind));
    }
    for (const WindowOption& o : kWindowOptions) {
        settings.setValue(windowKey(o.key), config.window.*o.member);
    }
    settings.sync();
    return settings.status() == QSettings::NoError;
}

QString defaultConfigPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           QStringLiteral("/qkrellm/qkrellm.conf");
}

} // namespace qk::core
