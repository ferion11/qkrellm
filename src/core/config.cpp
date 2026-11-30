// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/config.h"

#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>
#include <utility>

namespace qk::core {

namespace {

constexpr std::array<std::string_view, kPanelKindCount> kKeys{
    "clock", "cpu", "load", "mem",     "swap",    "disk",
    "fs",    "net", "wifi", "sensors", "battery", "uptime",
};

// QSettings maps the INI [General] section to top-level keys.
constexpr auto kVersionKey = "configVersion";
constexpr auto kOrderKey = "order";

std::size_t indexOf(PanelKind kind)
{
    return static_cast<std::size_t>(kind);
}

QString enabledKey(PanelKind kind)
{
    const std::string_view key = panelKindKey(kind);
    return QString::fromLatin1(key.data(), static_cast<qsizetype>(key.size())) +
           QStringLiteral("/enabled");
}

/// Every key of the file ("Section/key" -> value). Migrations rewrite this copy, never the
/// file: only saveConfig() writes.
using Values = QVariantMap;
/// One step: rewrites keys of version N into version N + 1.
using Migration = void (*)(Values&);
/// migrations[N - 1] upgrades version N. Empty until configVersion 2 exists.
constexpr std::array<Migration, Config::kVersion - 1> kMigrations{};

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

std::vector<PanelKind> readOrder(const Values& values, std::vector<std::string>& warnings)
{
    std::vector<PanelKind> order;
    if (values.contains(kOrderKey)) {
        // A comma list is a QStringList; a single name is a QString.
        QStringList items = values.value(kOrderKey).toStringList();
        if (items.size() == 1) {
            // A quoted list ("cpu, mem") reaches us as one string: split it too.
            items = items.front().split(u',', Qt::SkipEmptyParts);
        }
        for (const QString& item : std::as_const(items)) {
            const QByteArray name = item.trimmed().toLatin1();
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

} // namespace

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

    load.config.order = readOrder(values, load.warnings);
    for (std::size_t i = 0; i < kPanelKindCount; ++i) {
        const auto kind = static_cast<PanelKind>(i);
        const QString key = enabledKey(kind);
        if (!values.contains(key)) {
            continue;
        }
        if (const auto value = parseBool(values.value(key).toString())) {
            load.config.panel(kind).enabled = *value;
        } else {
            load.warnings.push_back(key.toStdString() + ": expected true or false");
        }
    }
    return load;
}

bool saveConfig(const Config& config, QSettings& settings)
{
    if (settings.value(kVersionKey).toInt() > Config::kVersion) {
        return false;
    }
    settings.setValue(kVersionKey, Config::kVersion);
    QStringList order;
    for (const PanelKind kind : config.order) {
        const std::string_view key = panelKindKey(kind);
        order.append(QString::fromLatin1(key.data(), static_cast<qsizetype>(key.size())));
    }
    settings.setValue(kOrderKey, order);
    for (std::size_t i = 0; i < kPanelKindCount; ++i) {
        const auto kind = static_cast<PanelKind>(i);
        settings.setValue(enabledKey(kind), config.panel(kind).enabled);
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
