// SPDX-License-Identifier: GPL-3.0-or-later
// UTF-8 -> UTF-16 for plugin text (pluginhost/utf8.h): no allocation, U+FFFD for invalid
// input, never a code point cut in half.
#include "pluginhost/utf8.h"

#include <QObject>
#include <QTest>

#include <array>
#include <string>
#include <string_view>

using qk::pluginhost::kMaxTextUnits;
using qk::pluginhost::utf8ToUtf16;

namespace {

std::u16string convert(std::string_view utf8)
{
    std::array<char16_t, kMaxTextUnits> out{};
    const std::size_t n = utf8ToUtf16(utf8, out);
    return {out.data(), n};
}

std::string repeat(std::string_view s, int times)
{
    std::string r;
    for (int i = 0; i < times; ++i) {
        r += s;
    }
    return r;
}

class TestUtf8 final : public QObject
{
    Q_OBJECT

private slots:
    void ascii()
    {
        QVERIFY(convert("hello") == u"hello");
        QVERIFY(convert("").empty());
    }

    void textTruncatedOnCodePoints()
    {
        QCOMPARE(convert(repeat("é", 40)).size(), std::size_t{31});
        QVERIFY(convert(repeat("é", 40)) == std::u16string(31, u'é'));
        // An emoji is two UTF-16 units: kept only when both fit.
        QCOMPARE(convert(repeat("a", 30) + "😀").size(), std::size_t{30});
        const std::u16string fits = convert(repeat("a", 29) + "😀");
        QCOMPARE(fits.size(), std::size_t{31});
        QVERIFY(fits.substr(29) == u"😀");
    }

    void invalidUtf8BecomesReplacement()
    {
        QVERIFY(convert("\xff") == u"�");
        QVERIFY(convert("a\xc0\xaf"
                        "b") == u"a�b");              // overlong '/'
        QVERIFY(convert("\x80x") == u"�x");           // lone continuation byte
        QVERIFY(convert("x\xe2\x82") == u"x�");       // truncated sequence
        QVERIFY(convert("\xed\xa0\x80") == u"�");     // UTF-8 encoded surrogate
        QVERIFY(convert("\xf4\x90\x80\x80") == u"�"); // above U+10FFFF
        QVERIFY(convert("\xe2\x82\xac") == u"€");
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestUtf8)
#include "tst_utf8.moc"
