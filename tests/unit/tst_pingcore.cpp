// SPDX-License-Identifier: GPL-3.0-or-later
// The ping plugin's pure helpers (plugins/ping/pingcore.h): row keys, echo packets, replies.
#include "pingcore.h"

#include <QObject>
#include <QTest>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>

#include <sys/socket.h>

namespace {

std::string key(const char* name)
{
    std::array<char, 32> out{};
    const std::size_t length = ping_row_key(name, out.data(), out.size());
    const std::string text(out.data());
    return text.size() == length ? text : std::string("<length mismatch>");
}

class TestPingCore final : public QObject
{
    Q_OBJECT

private slots:
    void rowKeys()
    {
        QCOMPARE(key("1.1.1.1"), std::string("1-1-1-1"));
        QCOMPARE(key("Router.LAN"), std::string("router-lan"));
        QCOMPARE(key("::1"), std::string("--1"));
        QCOMPARE(key(""), std::string("host"));
        QCOMPARE(key("a-very-long-host-name.example.internal.lan"),
                 std::string("a-very-long-host-name-example-i")); // 31 characters
    }

    void echoRequest()
    {
        std::array<std::uint8_t, 64> buf{};
        QCOMPARE(ping_build_echo(buf.data(), buf.size(), AF_INET, 0x1234), std::size_t{16});
        const std::array<std::uint8_t, 8> v4{0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x34};
        QVERIFY(std::memcmp(buf.data(), v4.data(), v4.size()) == 0);
        QCOMPARE(ping_build_echo(buf.data(), buf.size(), AF_INET6, 7), std::size_t{16});
        QCOMPARE(buf[0], std::uint8_t{128});
        QCOMPARE(buf[7], std::uint8_t{7});
        QCOMPARE(ping_build_echo(buf.data(), 15, AF_INET, 1), std::size_t{0});
        QCOMPARE(ping_build_echo(buf.data(), buf.size(), AF_UNIX, 1), std::size_t{0});
    }

    void parseReply()
    {
        std::array<std::uint8_t, 16> reply{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x34};
        std::uint16_t seq = 0;
        QCOMPARE(ping_parse_reply(reply.data(), reply.size(), AF_INET, &seq), 1);
        QCOMPARE(seq, std::uint16_t{0x1234});
        reply[0] = 129;
        seq = 0;
        QCOMPARE(ping_parse_reply(reply.data(), reply.size(), AF_INET6, &seq), 1);
        QCOMPARE(seq, std::uint16_t{0x1234});
        QCOMPARE(ping_parse_reply(reply.data(), reply.size(), AF_INET, &seq), 0); // v6 type
        reply[0] = 8; // a request, not a reply
        QCOMPARE(ping_parse_reply(reply.data(), reply.size(), AF_INET, &seq), 0);
        reply[0] = 0;
        QCOMPARE(ping_parse_reply(reply.data(), 7, AF_INET, &seq), 0); // truncated
    }

    void elapsed()
    {
        const timespec start{.tv_sec = 10, .tv_nsec = 999'500'000};
        const timespec end{.tv_sec = 12, .tv_nsec = 0};
        QCOMPARE(ping_elapsed_ms(start, end), 1000.5);
    }

    void pingNotPermittedHint()
    {
        QVERIFY(std::strstr(ping_socket_hint(EACCES), "ping_group_range") != nullptr);
        QVERIFY(std::strstr(ping_socket_hint(EPERM), "ping_group_range") != nullptr);
        QVERIFY(std::strstr(ping_socket_hint(EAFNOSUPPORT), "socket()") != nullptr);
    }
};

} // namespace

QTEST_GUILESS_MAIN(TestPingCore)
#include "tst_pingcore.moc"
