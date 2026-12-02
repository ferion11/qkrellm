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

#include <netdb.h>
#include <sys/socket.h>

namespace {

std::string key(const char* name)
{
    std::array<char, 32> out{};
    const std::size_t length = ping_row_key(name, out.data(), out.size());
    const std::string text(out.data());
    return text.size() == length ? text : std::string("<length mismatch>");
}

/// A sockaddr_in/in6 as the generic sockaddr getaddrinfo() lists hold.
template<typename T>
sockaddr* asSockaddr(T* address)
{
    return reinterpret_cast<sockaddr*>(address); // NOLINT(*-pro-type-reinterpret-cast)
}

class TestPingCore final : public QObject
{
    Q_OBJECT

private slots:
    void pickAddresses()
    {
        // The first address, then the first one of the other family; others are skipped.
        sockaddr_in6 v6a{};
        v6a.sin6_family = AF_INET6;
        sockaddr_in6 v6b{};
        v6b.sin6_family = AF_INET6;
        sockaddr_in v4{};
        v4.sin_family = AF_INET;
        addrinfo last{};
        last.ai_family = AF_INET;
        last.ai_addrlen = sizeof v4;
        last.ai_addr = asSockaddr(&v4);
        addrinfo second{};
        second.ai_family = AF_INET6;
        second.ai_addrlen = sizeof v6b;
        second.ai_addr = asSockaddr(&v6b);
        second.ai_next = &last;
        addrinfo first{};
        first.ai_family = AF_INET6;
        first.ai_addrlen = sizeof v6a;
        first.ai_addr = asSockaddr(&v6a);
        first.ai_next = &second;
        std::array<const addrinfo*, 2> picked{};
        QCOMPARE(ping_pick_addresses(&first, picked.data()), 2);
        QCOMPARE(picked[0], &first);
        QCOMPARE(picked[1], &last);
        // One family only.
        QCOMPARE(ping_pick_addresses(&second, picked.data()), 2); // second -> last
        QCOMPARE(ping_pick_addresses(&last, picked.data()), 1);
        QCOMPARE(picked[0], &last);
        QVERIFY(picked[1] == nullptr);
        // Unknown families and oversized addresses are skipped.
        addrinfo odd{};
        odd.ai_family = AF_UNIX;
        odd.ai_addrlen = sizeof v4;
        odd.ai_addr = asSockaddr(&v4);
        odd.ai_next = &last;
        QCOMPARE(ping_pick_addresses(&odd, picked.data()), 1);
        QCOMPARE(picked[0], &last);
        addrinfo huge = last;
        huge.ai_addrlen = sizeof(sockaddr_storage) + 1;
        huge.ai_next = nullptr;
        QCOMPARE(ping_pick_addresses(&huge, picked.data()), 0);
        QCOMPARE(ping_pick_addresses(nullptr, picked.data()), 0);
    }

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
