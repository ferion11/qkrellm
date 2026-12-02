// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/theme.h"
#include "ui/themeloader.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <string>

using qk::ui::loadTheme;
using qk::ui::Theme;
using qk::ui::themeNamed;
using qk::ui::themeNames;
using qk::ui::themePath;

namespace {

bool sameTheme(const Theme& a, const Theme& b)
{
    return a.windowBackground == b.windowBackground && a.chartBackground == b.chartBackground &&
           a.chartGrid == b.chartGrid && a.text == b.text && a.dimText == b.dimText &&
           a.seriesPrimary == b.seriesPrimary && a.seriesSecondary == b.seriesSecondary &&
           a.seriesMuted == b.seriesMuted && a.panelWidth == b.panelWidth &&
           a.chartHeight == b.chartHeight && a.panelPadding == b.panelPadding;
}

bool writeText(const QString& path, const QByteArray& text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(text) == text.size();
}

/// WCAG 2 relative luminance of an sRGB colour.
double luminance(const QColor& c)
{
    const auto channel = [](float component) {
        const auto v = static_cast<double>(component);
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return (0.2126 * channel(c.redF())) + (0.7152 * channel(c.greenF())) +
           (0.0722 * channel(c.blueF()));
}

/// WCAG 2 contrast ratio between two colours (1 to 21).
double contrast(const QColor& a, const QColor& b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

class TestTheme final : public QObject
{
    Q_OBJECT

private slots:
    void darkEqualsDefaults()
    {
        const auto load = themeNamed("dark");
        QVERIFY(load.warnings.empty());
        QVERIFY(sameTheme(load.theme, Theme{}));
    }

    void lightLoads()
    {
        const auto load = themeNamed("light");
        QVERIFY(load.warnings.empty());
        QCOMPARE(load.theme.text, QColor(0x11, 0x14, 0x17));
        QCOMPARE(load.theme.panelWidth, Theme{}.panelWidth);
    }

    void builtInContrast_data()
    {
        QTest::addColumn<std::string>("name");
        QTest::newRow("dark") << std::string("dark");
        QTest::newRow("light") << std::string("light");
    }

    // Labels (dimText) at >= 8:1 and values (text) at >= 13:1 against both backgrounds, so
    // the thin bitmap font stays readable (WCAG contrast ratio).
    void builtInContrast()
    {
        QFETCH(std::string, name);
        const auto load = themeNamed(name);
        QVERIFY(load.warnings.empty());
        const Theme& t = load.theme;
        for (const QColor& background : {t.windowBackground, t.chartBackground}) {
            QVERIFY2(contrast(t.dimText, background) >= 8.0,
                     qPrintable(QStringLiteral("dimText %1 on %2: %3")
                                    .arg(t.dimText.name(), background.name())
                                    .arg(contrast(t.dimText, background))));
            QVERIFY2(contrast(t.text, background) >= 13.0,
                     qPrintable(QStringLiteral("text %1 on %2: %3")
                                    .arg(t.text.name(), background.name())
                                    .arg(contrast(t.text, background))));
        }
    }

    void partialAndBadKeys()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("theme.ini"));
        QVERIFY(writeText(path, "[Colors]\ntext=#ff0000\ndimText=#12345\n"
                                "[Sizes]\npanelWidth=9999\nchartHeight=20\n"));
        const auto load = loadTheme(path);
        QCOMPARE(load.theme.text, QColor(0xff, 0, 0));
        QCOMPARE(load.theme.dimText, Theme{}.dimText);
        QCOMPARE(load.theme.panelWidth, Theme{}.panelWidth);
        QCOMPARE(load.theme.chartHeight, 20);
        QCOMPARE(load.warnings.size(), std::size_t{2});
    }

    void unknownKeysWarn()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("theme.ini"));
        QVERIFY(writeText(path, "[Colors]\ntext=#00ff00\nbogus=#000000\n[Nope]\na=1\nb=2\n"));
        const auto load = loadTheme(path);
        QCOMPARE(load.theme.text, QColor(0, 0xff, 0));
        QCOMPARE(load.warnings.size(), std::size_t{2});
        QCOMPARE(load.warnings.at(0), std::string("theme.ini: [Colors] unknown key bogus"));
        QCOMPARE(load.warnings.at(1), std::string("theme.ini: unknown section [Nope]"));
    }

    void syntaxErrorWarns()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("theme.ini"));
        QVERIFY(writeText(path, "[Colors\ntext=#00ff00\n"));
        const auto load = loadTheme(path);
        QVERIFY(std::ranges::find(load.warnings, std::string("theme.ini: syntax error")) !=
                load.warnings.end());
    }

    void dotNamesRejected()
    {
        // "." and ".." would name the themes directory or its parent.
        QTemporaryDir dir;
        QVERIFY(writeText(dir.filePath(QStringLiteral("qkrellm/themes/theme.ini")),
                          "[Colors]\ntext=#00ff00\n"));
        QVERIFY(writeText(dir.filePath(QStringLiteral("qkrellm/theme.ini")),
                          "[Colors]\ntext=#00ff00\n"));
        const QByteArray saved = qgetenv("XDG_DATA_HOME");
        qputenv("XDG_DATA_HOME", dir.path().toLocal8Bit());
        const auto restore = qScopeGuard([&saved] {
            if (saved.isNull()) {
                qunsetenv("XDG_DATA_HOME");
            } else {
                qputenv("XDG_DATA_HOME", saved);
            }
        });
        for (const char* name : {".", "..", ""}) {
            QVERIFY2(themePath(name).isEmpty(), name);
            const auto load = themeNamed(name);
            QVERIFY(sameTheme(load.theme, Theme{}));
            QCOMPARE(load.warnings.size(), std::size_t{1});
        }
    }

    void unknownName()
    {
        const auto load = themeNamed("no-such-theme");
        QVERIFY(sameTheme(load.theme, Theme{}));
        QCOMPARE(load.warnings.size(), std::size_t{1});
    }

    void userThemes()
    {
        QTemporaryDir dir;
        QVERIFY(writeText(dir.filePath(QStringLiteral("qkrellm/themes/mine/theme.ini")),
                          "[Colors]\ntext=#00ff00\n"));
        qputenv("XDG_DATA_HOME", dir.path().toLocal8Bit());
        const auto names = themeNames();
        QCOMPARE(names.at(0), std::string("dark"));
        QCOMPARE(names.at(1), std::string("light"));
        QVERIFY(std::ranges::find(names, std::string("mine")) != names.end());
        QVERIFY(themePath("mine").endsWith(QStringLiteral("qkrellm/themes/mine/theme.ini")));
        QCOMPARE(themeNamed("mine").theme.text, QColor(0, 0xff, 0));
        qunsetenv("XDG_DATA_HOME");
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestTheme)
#include "tst_theme.moc"
