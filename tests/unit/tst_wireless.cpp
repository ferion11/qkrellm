// SPDX-License-Identifier: GPL-3.0-or-later
#include "sensors/wireless.h"

#include <QFile>
#include <QObject>
#include <QTest>

#include <string>
#include <string_view>

using qk::sensors::parseWireless;
using qk::sensors::Wireless;

namespace {

constexpr auto kHeader =
    "Inter-| sta-|   Quality        |   Discarded packets               | Missed | WE\n"
    " face | tus | link level noise |  nwid  crypt   frag  retry   misc | beacon | 22\n";

QByteArray fixture()
{
    QFile f(QStringLiteral(QK_FIXTURES_DIR "/proc/linux-6.18-x86_64-20cpu/proc/net/wireless"));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

std::optional<Wireless> parseBody(const std::string& body)
{
    return parseWireless(std::string(kHeader) + body);
}

/// A line as the kernel prints it (net/wireless/wext-proc.c).
std::string line(const char* name, int quality, char qf, int level, char lf, int noise, char nf)
{
    std::array<char, 128> buf{};
    std::snprintf(buf.data(), buf.size(),
                  "%6s: %04x  %3d%c  %3d%c  %3d%c  %6d %6d %6d %6d %6d   %6d\n", name, 0, quality,
                  qf, level, lf, noise, nf, 0, 0, 0, 34, 2018, 0);
    return {buf.data()};
}

class TestWireless final : public QObject
{
    Q_OBJECT

private slots:
    void parsesRealFixture()
    {
        const QByteArray text = fixture();
        QVERIFY(!text.isEmpty());
        const auto w = parseWireless({text.constData(), static_cast<std::size_t>(text.size())});
        QVERIFY(w);
        QCOMPARE(w->count, std::size_t{1});
        const auto& itf = w->interfaces.at(0);
        QCOMPARE(itf.name(), std::string_view("wlan0"));
        QCOMPARE(itf.quality, 40);
        QVERIFY(itf.qualityUpdated);
        QCOMPARE(itf.level, -70);
        QVERIFY(itf.levelUpdated);
        QCOMPARE(itf.noise, -256);
        QVERIFY(!itf.noiseUpdated);
        QVERIFY(!w->truncated);
    }

    void headerOnly()
    {
        const auto w = parseBody("");
        QVERIFY(w);
        QCOMPARE(w->count, std::size_t{0});
    }

    void disconnectedHasNoFlags()
    {
        const auto w = parseBody(line("wlan0", 0, ' ', 0, ' ', 0, ' '));
        QVERIFY(w);
        QCOMPARE(w->count, std::size_t{1});
        QVERIFY(!w->interfaces.at(0).levelUpdated);
        QVERIFY(!w->interfaces.at(0).qualityUpdated);
    }

    void twoInterfacesAndFind()
    {
        const auto w = parseBody(line("wlan0", 40, '.', -70, '.', -256, ' ') +
                                 line("wlp3s0", 60, '.', -51, '.', -95, '.'));
        QVERIFY(w);
        QCOMPARE(w->count, std::size_t{2});
        QCOMPARE(w->find("wlp3s0"), std::optional<std::size_t>(1));
        QCOMPARE(w->interfaces.at(1).level, -51);
        QCOMPARE(w->interfaces.at(1).noise, -95);
        QVERIFY(w->interfaces.at(1).noiseUpdated);
        QVERIFY(!w->find("eth0"));
    }

    void badLinesAreSkipped()
    {
        const auto w =
            parseBody(line("wlan0123456789ab", 40, '.', -70, '.', -256, ' ') + // 16
                      " wlan1: 0000\n" +                                       // short
                      " wlan2: 0000   4x.  -70.  -256\n" +                     // junk
                      "garbage without colon\n" + line("wlan3", 40, '.', -70, '.', -256, ' '));
        QVERIFY(w);
        QCOMPARE(w->count, std::size_t{1});
        QCOMPARE(w->interfaces.at(0).name(), std::string_view("wlan3"));
    }

    void tooManyInterfaces()
    {
        std::string body;
        for (int i = 0; i < 20; ++i) {
            body += line(("wlan" + std::to_string(i)).c_str(), 40, '.', -70, '.', -256, ' ');
        }
        const auto w = parseBody(body);
        QVERIFY(w);
        QCOMPARE(w->count, Wireless::kMaxInterfaces);
        QVERIFY(w->truncated);
    }

    void notAWirelessFile()
    {
        QVERIFY(!parseWireless("MemTotal: 1 kB\n"));
        QVERIFY(!parseWireless(""));
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestWireless)
#include "tst_wireless.moc"
