// SPDX-License-Identifier: GPL-3.0-or-later
#include "allocprobe.h"
#include "core/clockformat.h"

#include <QObject>
#include <QString>
#include <QTest>

#include <array>
#include <ctime>

using qk::core::ClockFormat;

namespace {

/// 2026-12-01 (a Tuesday) at `hour`:`minute`:05.
std::tm at(int hour, int minute)
{
    std::tm t{};
    t.tm_year = 2026 - 1900;
    t.tm_mon = 11;
    t.tm_mday = 1;
    t.tm_wday = 2;
    t.tm_hour = hour;
    t.tm_min = minute;
    t.tm_sec = 5;
    return t;
}

QString render(const QString& pattern, const std::tm& t)
{
    std::array<char16_t, 64> buffer{};
    const ClockFormat format(pattern);
    const std::size_t n = format.format(t, buffer);
    return QStringView(buffer.data(), static_cast<qsizetype>(n)).toString();
}

class TestClockFormat final : public QObject
{
    Q_OBJECT

private slots:
    void numericFields()
    {
        QCOMPARE(render(QStringLiteral("MM-dd"), at(7, 38)), QStringLiteral("12-01"));
        QCOMPARE(render(QStringLiteral("HH:mm"), at(7, 38)), QStringLiteral("07:38"));
        QCOMPARE(render(QStringLiteral("yyyy-MM-dd"), at(7, 38)), QStringLiteral("2026-12-01"));
        QCOMPARE(render(QStringLiteral("d/M/yy"), at(7, 38)), QStringLiteral("1/12/26"));
        QCOMPARE(render(QStringLiteral("H:m:ss"), at(7, 8)), QStringLiteral("7:8:05"));
    }

    void twelveHour()
    {
        // As QDateTime: h/hh are 12-hour only when the pattern shows AM/PM.
        QCOMPARE(render(QStringLiteral("h:mm"), at(19, 5)), QStringLiteral("19:05"));
        QCOMPARE(render(QStringLiteral("hh:mm"), at(7, 5)), QStringLiteral("07:05"));
        const QLocale locale = QLocale::system();
        QCOMPARE(render(QStringLiteral("h:mm AP"), at(19, 5)),
                 QStringLiteral("7:05 ") + locale.pmText().toUpper());
        QCOMPARE(render(QStringLiteral("hh:mm ap"), at(0, 5)),
                 QStringLiteral("12:05 ") + locale.amText().toLower());
    }

    void namesFromTheLocale()
    {
        const QLocale locale = QLocale::system();
        QCOMPARE(render(QStringLiteral("ddd"), at(7, 0)), locale.dayName(2, QLocale::ShortFormat));
        QCOMPARE(render(QStringLiteral("MMMM"), at(7, 0)), locale.monthName(12));
    }

    void quotesAndLiterals()
    {
        QCOMPARE(render(QStringLiteral("'at' HH'h'"), at(7, 38)), QStringLiteral("at 07h"));
        QCOMPARE(render(QStringLiteral("''"), at(7, 38)), QStringLiteral("'"));
        QCOMPARE(render(QStringLiteral("Q x-"), at(7, 38)), QStringLiteral("Q x-"));
        QCOMPARE(render(QStringLiteral("'unterminated"), at(7, 38)),
                 QStringLiteral("unterminated"));
    }

    void truncatesToTheBuffer()
    {
        const ClockFormat format(QString(200, u'x'));
        std::array<char16_t, 32> buffer{};
        QCOMPARE(format.format(at(7, 0), buffer), std::size_t{32});
    }

    void formattingDoesNotAllocate()
    {
        if constexpr (!qk::test::AllocProbe::kAvailable) {
            QSKIP("allocation probe needs glibc and no AddressSanitizer");
        }
        const ClockFormat format(QStringLiteral("dddd d MMMM yyyy 'at' hh:mm:ss AP"));
        std::array<char16_t, 64> buffer{};
        const std::tm t = at(19, 5);
        qk::test::AllocProbe::start();
        std::size_t total = 0;
        for (int i = 0; i < 1000; ++i) {
            total += format.format(t, buffer);
        }
        QCOMPARE(qk::test::AllocProbe::stop().calls, 0L);
        QVERIFY(total > 0);
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestClockFormat)
#include "tst_clockformat.moc"
