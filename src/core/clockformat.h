// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <array>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <span>
#include <string>
#include <vector>

namespace qk::core {

/// A QDateTime-like pattern parsed once, then formatted every tick without allocating.
/// Fields: d dd ddd dddd (day; short/long weekday name), M MM MMM MMMM (month; short/long
/// name), yy yyyy, h hh (12-hour with AP/ap in the pattern, else 24-hour, as QDateTime),
/// H HH, m mm, s ss, AP / ap. 'quoted' text is literal and ''
/// is a quote; any other character is literal. Names come from QLocale::system() when the
/// pattern is parsed (setup time).
class ClockFormat
{
public:
    explicit ClockFormat(const QString& pattern);

    /// Writes `time` into `out` (truncated to out.size() UTF-16 units); returns the length.
    [[nodiscard]] std::size_t format(const std::tm& time, std::span<char16_t> out) const;

private:
    enum class Field : std::uint8_t {
        Literal,
        Day,
        Day2,
        DayShortName,
        DayLongName,
        Month,
        Month2,
        MonthShortName,
        MonthLongName,
        Year2,
        Year4,
        Hour12,
        Hour12Two,
        Hour24,
        Hour24Two,
        Minute,
        Minute2,
        Second,
        Second2,
        AmPmUpper,
        AmPmLower,
    };
    struct Token
    {
        Field field = Field::Literal;
        std::size_t offset = 0; ///< Literal: into m_literals
        std::size_t length = 0;
    };

    void addLiteral(QStringView text);

    std::vector<Token> m_tokens;
    std::u16string m_literals;
    std::array<std::u16string, 7> m_dayShort; ///< Monday first, as QLocale
    std::array<std::u16string, 7> m_dayLong;
    std::array<std::u16string, 12> m_monthShort;
    std::array<std::u16string, 12> m_monthLong;
    std::array<std::u16string, 2> m_amPmUpper; ///< the locale's AM/PM text, upper case
    std::array<std::u16string, 2> m_amPmLower;
};

} // namespace qk::core
