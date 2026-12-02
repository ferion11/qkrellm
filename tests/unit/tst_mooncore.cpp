// SPDX-License-Identifier: GPL-3.0-or-later
// The moon plugin's pure helpers (plugins/moon/mooncore.h): phase, text, frames, drawing.
#include "mooncore.h"

#include <QObject>
#include <QTest>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace {

// Reference phases (UTC), from published almanacs.
constexpr double kNewMoon = 1704974220;      // 2024-01-11 11:57
constexpr double kFirstQuarter = 1705549980; // 2024-01-18 03:53
constexpr double kFullMoon = 1706205240;     // 2024-01-25 17:54
constexpr double kLastQuarter = 1706915880;  // 2024-02-02 23:18

std::string text(double illuminated, int waxing)
{
    std::array<char, 16> out{};
    moon_text(moon_phase{.illuminated = illuminated, .waxing = waxing, .frame = 0}, out.data(),
              out.size());
    return out.data();
}

class TestMoonCore final : public QObject
{
    Q_OBJECT

private slots:
    void knownPhases()
    {
        const moon_phase newMoon = moon_phase_at(kNewMoon);
        QVERIFY2(newMoon.illuminated < 0.01, qPrintable(QString::number(newMoon.illuminated)));
        QVERIFY(newMoon.frame == 0 || newMoon.frame == 31);

        const moon_phase first = moon_phase_at(kFirstQuarter);
        QVERIFY2(std::abs(first.illuminated - 0.5) < 0.02,
                 qPrintable(QString::number(first.illuminated)));
        QVERIFY(first.waxing);
        QCOMPARE(first.frame, 8);

        const moon_phase full = moon_phase_at(kFullMoon);
        QVERIFY2(full.illuminated > 0.99, qPrintable(QString::number(full.illuminated)));
        QCOMPARE(full.frame, 16);

        const moon_phase last = moon_phase_at(kLastQuarter);
        QVERIFY2(std::abs(last.illuminated - 0.5) < 0.02,
                 qPrintable(QString::number(last.illuminated)));
        QVERIFY(!last.waxing);
        QCOMPARE(last.frame, 24);
    }

    void texts()
    {
        QCOMPARE(text(0.005, 1), std::string("New"));
        QCOMPARE(text(0.995, 0), std::string("Full"));
        QCOMPARE(text(0.64, 1), std::string("Wax 64%"));
        QCOMPARE(text(0.30, 0), std::string("Wane 30%"));
    }

    void southernMirrors()
    {
        QCOMPARE(moon_southern_frame(8), 24);
        QCOMPARE(moon_southern_frame(24), 8);
        QCOMPARE(moon_southern_frame(0), 0);
        QCOMPARE(moon_southern_frame(16), 16);
    }

    void drawLitSide()
    {
        constexpr int kSize = 32;
        std::vector<std::uint8_t> rgba(std::size_t{kSize} * kSize * 4);
        moon_draw(moon_phase_at(kFirstQuarter), kSize, rgba.data());
        const auto at = [&](int x, int y, int channel) {
            const auto index = (((y * kSize) + x) * 4) + channel;
            return rgba[static_cast<std::size_t>(index)];
        };
        QVERIFY(at(22, 16, 0) > at(9, 16, 0) + 60); // waxing, northern view: lit on the right
        QCOMPARE(at(0, 0, 3), std::uint8_t{0});     // outside the disc: transparent
        QCOMPARE(at(9, 16, 3), std::uint8_t{255});  // the dark side is still the disc
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestMoonCore)
#include "tst_mooncore.moc"
