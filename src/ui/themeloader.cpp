// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/themeloader.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

namespace qk::ui {

namespace {

constexpr std::array<const char*, 2> kBuiltIn{"dark", "light"};

QString userThemesDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/qkrellm/themes");
}

struct ColorKey
{
    const char* key;
    QColor Theme::* member;
};
constexpr std::array<ColorKey, 8> kColors{
    {
        {.key = "windowBackground", .member = &Theme::windowBackground},
        {.key = "chartBackground", .member = &Theme::chartBackground},
        {.key = "chartGrid", .member = &Theme::chartGrid},
        {.key = "text", .member = &Theme::text},
        {.key = "dimText", .member = &Theme::dimText},
        {.key = "seriesPrimary", .member = &Theme::seriesPrimary},
        {.key = "seriesSecondary", .member = &Theme::seriesSecondary},
        {.key = "seriesMuted", .member = &Theme::seriesMuted},
    },
};

struct SizeKey
{
    const char* key;
    int Theme::* member;
    int min;
    int max;
};
constexpr std::array<SizeKey, 3> kSizes{
    {
        {.key = "panelWidth", .member = &Theme::panelWidth, .min = 40, .max = 400},
        {.key = "chartHeight", .member = &Theme::chartHeight, .min = 4, .max = 200},
        {.key = "panelPadding", .member = &Theme::panelPadding, .min = 0, .max = 10},
    },
};

/// "#rrggbb" or "#aarrggbb" only: QColor would also accept names ("blue") and other forms
/// whose meaning depends on the Qt version.
std::optional<QColor> parseColor(const QString& text)
{
    const QString t = text.trimmed();
    if (!t.startsWith(u'#') || (t.size() != 7 && t.size() != 9)) {
        return std::nullopt;
    }
    QColor color = QColor::fromString(t);
    return color.isValid() ? std::optional(color) : std::nullopt;
}

} // namespace

ThemeLoad loadTheme(const QString& path, const Theme& base)
{
    ThemeLoad load{.theme = base, .warnings = {}};
    const QSettings ini(path, QSettings::IniFormat);
    const std::string where = QFileInfo(path).fileName().toStdString();
    if (ini.status() == QSettings::FormatError) {
        load.warnings.push_back(where + ": syntax error");
    }
    // Typos are reported: a misspelt key would otherwise be ignored without a word.
    QStringList unknownSections;
    const QStringList keys = ini.allKeys();
    for (const QString& key : keys) {
        const qsizetype slash = key.indexOf(u'/');
        const QString section = slash < 0 ? QStringLiteral("General") : key.left(slash);
        const QString name = key.mid(slash + 1);
        const auto is = [&name](const auto& entry) { return name == QLatin1StringView(entry.key); };
        if (section == u"Colors" || section == u"Sizes") {
            const bool known = section == u"Colors" ? std::ranges::any_of(kColors, is)
                                                    : std::ranges::any_of(kSizes, is);
            if (!known) {
                load.warnings.push_back(where + ": [" + section.toStdString() + "] unknown key " +
                                        name.toStdString());
            }
        } else if (!unknownSections.contains(section)) {
            unknownSections.append(section);
            load.warnings.push_back(where + ": unknown section [" + section.toStdString() + "]");
        }
    }
    for (const ColorKey& c : kColors) {
        const QString key = QStringLiteral("Colors/") + QLatin1StringView(c.key);
        if (!ini.contains(key)) {
            continue;
        }
        if (const auto color = parseColor(ini.value(key).toString())) {
            load.theme.*c.member = *color;
        } else {
            load.warnings.push_back(where + ": " + c.key + ": expected #rrggbb");
        }
    }
    for (const SizeKey& s : kSizes) {
        const QString key = QStringLiteral("Sizes/") + QLatin1StringView(s.key);
        if (!ini.contains(key)) {
            continue;
        }
        bool ok = false;
        const int value = ini.value(key).toString().trimmed().toInt(&ok);
        if (ok && value >= s.min && value <= s.max) {
            load.theme.*s.member = value;
        } else {
            load.warnings.push_back(where + ": " + s.key + ": expected " + std::to_string(s.min) +
                                    ".." + std::to_string(s.max));
        }
    }
    return load;
}

std::vector<std::string> themeNames()
{
    std::vector<std::string> names(kBuiltIn.begin(), kBuiltIn.end());
    QStringList user = QDir(userThemesDir()).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    user.sort();
    for (const QString& dir : std::as_const(user)) {
        std::string name = dir.toStdString();
        if (QFileInfo::exists(userThemesDir() + u'/' + dir + QStringLiteral("/theme.ini")) &&
            std::ranges::find(names, name) == names.end()) {
            names.push_back(std::move(name));
        }
    }
    return names;
}

QString themePath(const std::string& name)
{
    if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos) {
        return {}; // not a theme directory name (".." would be the themes' parent)
    }
    QString user =
        userThemesDir() + u'/' + QString::fromStdString(name) + QStringLiteral("/theme.ini");
    if (QFileInfo::exists(user)) {
        return user;
    }
    if (std::ranges::find(kBuiltIn, name) != kBuiltIn.end()) {
        return QStringLiteral(":/qkrellm/themes/") + QString::fromStdString(name) +
               QStringLiteral(".ini");
    }
    return {};
}

ThemeLoad themeNamed(const std::string& name)
{
    const QString path = themePath(name);
    if (path.isEmpty()) {
        return {.theme = Theme(), .warnings = {"theme '" + name + "' not found; using dark"}};
    }
    return loadTheme(path);
}

} // namespace qk::ui
