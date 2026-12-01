// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/clockformat.h"

#include <QLocale>

#include <algorithm>
#include <optional>

namespace qk::core {

namespace {

std::u16string toU16(const QString& s)
{
    return s.toStdU16String();
}

/// Field for a run of `run` (1-4+) equal letters: number, two digits, short name, long name.
template<typename Field>
Field byLength(qsizetype run, const std::array<Field, 4>& fields)
{
    return fields.at(static_cast<std::size_t>(std::clamp<qsizetype>(run, 1, 4) - 1));
}

/// Bounded writer into the caller's buffer.
struct Writer
{
    std::span<char16_t> out;
    std::size_t n = 0;

    void put(char16_t c)
    {
        if (n < out.size()) {
            out[n++] = c;
        }
    }
    void put(const std::u16string& s)
    {
        for (const char16_t c : s) {
            put(c);
        }
    }
    void number(int value, std::size_t minDigits)
    {
        value = std::max(value, 0);
        std::array<char16_t, 10> digits{};
        std::size_t count = 0;
        digits.at(count++) = static_cast<char16_t>(u'0' + (value % 10)); // at least one digit
        value /= 10;
        while (value > 0 && count < digits.size()) {
            digits.at(count++) = static_cast<char16_t>(u'0' + (value % 10));
            value /= 10;
        }
        for (std::size_t i = count; i < minDigits; ++i) {
            put(u'0');
        }
        while (count > 0) {
            put(digits.at(--count));
        }
    }
};

} // namespace

ClockFormat::ClockFormat(const QString& pattern)
{
    const QLocale locale = QLocale::system();
    for (int i = 0; i < 7; ++i) {
        m_dayShort.at(static_cast<std::size_t>(i)) =
            toU16(locale.dayName(i + 1, QLocale::ShortFormat));
        m_dayLong.at(static_cast<std::size_t>(i)) =
            toU16(locale.dayName(i + 1, QLocale::LongFormat));
    }
    for (int i = 0; i < 12; ++i) {
        m_monthShort.at(static_cast<std::size_t>(i)) =
            toU16(locale.monthName(i + 1, QLocale::ShortFormat));
        m_monthLong.at(static_cast<std::size_t>(i)) =
            toU16(locale.monthName(i + 1, QLocale::LongFormat));
    }
    m_amPmUpper = {toU16(locale.amText().toUpper()), toU16(locale.pmText().toUpper())};
    m_amPmLower = {toU16(locale.amText().toLower()), toU16(locale.pmText().toLower())};

    const qsizetype size = pattern.size();
    qsizetype i = 0;
    while (i < size) {
        const QChar c = pattern.at(i);
        if (c == u'\'') { // quoted text, '' = a quote
            if (i + 1 < size && pattern.at(i + 1) == u'\'') {
                addLiteral(u"'");
                i += 2;
                continue;
            }
            qsizetype end = i + 1;
            QString text;
            while (end < size) {
                if (pattern.at(end) == u'\'') {
                    if (end + 1 < size && pattern.at(end + 1) == u'\'') {
                        text += u'\'';
                        end += 2;
                        continue;
                    }
                    break;
                }
                text += pattern.at(end++);
            }
            addLiteral(text);
            i = std::min(end + 1, size); // past the closing quote (or the end)
            continue;
        }
        if ((c == u'A' || c == u'a') && i + 1 < size &&
            pattern.at(i + 1) == (c == u'A' ? u'P' : u'p')) {
            m_tokens.push_back({.field = c == u'A' ? Field::AmPmUpper : Field::AmPmLower});
            i += 2;
            continue;
        }
        qsizetype run = 1;
        while (i + run < size && pattern.at(i + run) == c) {
            ++run;
        }
        std::optional<Field> field;
        switch (c.unicode()) {
        case u'd':
            field = byLength(
                run, std::array{Field::Day, Field::Day2, Field::DayShortName, Field::DayLongName});
            break;
        case u'M':
            field = byLength(run, std::array{
                                      Field::Month,
                                      Field::Month2,
                                      Field::MonthShortName,
                                      Field::MonthLongName,
                                  });
            break;
        case u'y':
            if (run >= 4) {
                field = Field::Year4;
                run = 4;
            } else if (run == 2) {
                field = Field::Year2;
            }
            break;
        case u'h':
            run = std::min<qsizetype>(run, 2);
            field = run == 1 ? Field::Hour12 : Field::Hour12Two;
            break;
        case u'H':
            run = std::min<qsizetype>(run, 2);
            field = run == 1 ? Field::Hour24 : Field::Hour24Two;
            break;
        case u'm':
            run = std::min<qsizetype>(run, 2);
            field = run == 1 ? Field::Minute : Field::Minute2;
            break;
        case u's':
            run = std::min<qsizetype>(run, 2);
            field = run == 1 ? Field::Second : Field::Second2;
            break;
        default:
            break;
        }
        if (field) {
            m_tokens.push_back({.field = *field});
        } else {
            addLiteral(QStringView(pattern).mid(i, run));
        }
        i += run;
    }
    // As QDateTime: h/hh are a 12-hour clock only when the pattern shows AM/PM.
    const bool amPm = std::ranges::any_of(m_tokens, [](const Token& t) {
        return t.field == Field::AmPmUpper || t.field == Field::AmPmLower;
    });
    if (!amPm) {
        for (Token& t : m_tokens) {
            if (t.field == Field::Hour12) {
                t.field = Field::Hour24;
            } else if (t.field == Field::Hour12Two) {
                t.field = Field::Hour24Two;
            }
        }
    }
}

void ClockFormat::addLiteral(QStringView text)
{
    if (text.isEmpty()) {
        return;
    }
    const std::size_t offset = m_literals.size();
    m_literals += text.toString().toStdU16String();
    m_tokens.push_back({
        .field = Field::Literal,
        .offset = offset,
        .length = static_cast<std::size_t>(text.size()),
    });
}

std::size_t ClockFormat::format(const std::tm& t, std::span<char16_t> out) const
{
    Writer w{.out = out};
    const int hour12 = t.tm_hour % 12 == 0 ? 12 : t.tm_hour % 12;
    const auto weekday = static_cast<std::size_t>((t.tm_wday + 6) % 7); // Monday = 0
    const auto month = static_cast<std::size_t>(std::clamp(t.tm_mon, 0, 11));
    for (const Token& token : m_tokens) {
        switch (token.field) {
        case Field::Literal:
            for (std::size_t i = 0; i < token.length; ++i) {
                w.put(m_literals[token.offset + i]);
            }
            break;
        case Field::Day:
            w.number(t.tm_mday, 1);
            break;
        case Field::Day2:
            w.number(t.tm_mday, 2);
            break;
        case Field::DayShortName:
            w.put(m_dayShort.at(weekday));
            break;
        case Field::DayLongName:
            w.put(m_dayLong.at(weekday));
            break;
        case Field::Month:
            w.number(t.tm_mon + 1, 1);
            break;
        case Field::Month2:
            w.number(t.tm_mon + 1, 2);
            break;
        case Field::MonthShortName:
            w.put(m_monthShort.at(month));
            break;
        case Field::MonthLongName:
            w.put(m_monthLong.at(month));
            break;
        case Field::Year2:
            w.number((t.tm_year + 1900) % 100, 2);
            break;
        case Field::Year4:
            w.number(t.tm_year + 1900, 4);
            break;
        case Field::Hour12:
            w.number(hour12, 1);
            break;
        case Field::Hour12Two:
            w.number(hour12, 2);
            break;
        case Field::Hour24:
            w.number(t.tm_hour, 1);
            break;
        case Field::Hour24Two:
            w.number(t.tm_hour, 2);
            break;
        case Field::Minute:
            w.number(t.tm_min, 1);
            break;
        case Field::Minute2:
            w.number(t.tm_min, 2);
            break;
        case Field::Second:
            w.number(t.tm_sec, 1);
            break;
        case Field::Second2:
            w.number(t.tm_sec, 2);
            break;
        case Field::AmPmUpper:
            w.put(m_amPmUpper.at(t.tm_hour < 12 ? 0 : 1));
            break;
        case Field::AmPmLower:
            w.put(m_amPmLower.at(t.tm_hour < 12 ? 0 : 1));
            break;
        }
    }
    return w.n;
}

} // namespace qk::core
