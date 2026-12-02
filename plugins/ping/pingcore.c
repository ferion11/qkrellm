/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pingcore.h"

#include <errno.h>
#include <netdb.h>
#include <string.h>
#include <sys/socket.h>

/* C naming by design. */
/* NOLINTBEGIN(readability-identifier-naming,misc-use-internal-linkage) */

enum {
    kIcmpEchoRequest = 8,
    kIcmpEchoReply = 0,
    kIcmp6EchoRequest = 128,
    kIcmp6EchoReply = 129,
    kIcmpHeader = 8,
    kMaxKey = 31,
};

size_t ping_row_key(const char* name, char* out, size_t size)
{
    size_t length = 0;
    const size_t limit = size - 1 < kMaxKey ? size - 1 : kMaxKey;
    for (const char* c = name; *c != '\0' && length < limit; ++c) {
        char k = *c;
        if (k >= 'A' && k <= 'Z') {
            k = (char)(k - 'A' + 'a');
        }
        out[length++] = ((k >= 'a' && k <= 'z') || (k >= '0' && k <= '9')) ? k : '-';
    }
    if (length == 0) {
        const char fallback[] = "host";
        length = sizeof fallback - 1 < limit ? sizeof fallback - 1 : limit;
        memcpy(out, fallback, length);
    }
    out[length] = '\0';
    return length;
}

size_t ping_build_echo(uint8_t* buf, size_t size, int family, uint16_t seq)
{
    if (size < PING_ECHO_SIZE || (family != AF_INET && family != AF_INET6)) {
        return 0;
    }
    memset(buf, 0, PING_ECHO_SIZE);
    buf[0] = family == AF_INET ? kIcmpEchoRequest : kIcmp6EchoRequest;
    buf[6] = (uint8_t)((unsigned)seq >> 8U);
    buf[7] = (uint8_t)(seq & 0xffU);
    memcpy(buf + kIcmpHeader, "qkrellm", 8); /* payload: 7 letters and the NUL */
    return PING_ECHO_SIZE;
}

int ping_parse_reply(const uint8_t* buf, size_t len, int family, uint16_t* seq)
{
    const int reply = family == AF_INET ? kIcmpEchoReply : kIcmp6EchoReply;
    if (len < kIcmpHeader || (family != AF_INET && family != AF_INET6) || buf[0] != reply) {
        return 0;
    }
    *seq = (uint16_t)(((unsigned)buf[6] << 8U) | (unsigned)buf[7]);
    return 1;
}

int ping_pick_addresses(const struct addrinfo* list, const struct addrinfo* picked[2])
{
    picked[0] = NULL;
    picked[1] = NULL;
    for (const struct addrinfo* a = list; a != NULL; a = a->ai_next) {
        const int usable = (a->ai_family == AF_INET || a->ai_family == AF_INET6) &&
                           a->ai_addr != NULL && a->ai_addrlen <= sizeof(struct sockaddr_storage);
        if (!usable) {
            continue;
        }
        if (picked[0] == NULL) {
            picked[0] = a;
        } else if (a->ai_family != picked[0]->ai_family) {
            picked[1] = a;
            return 2;
        }
    }
    return picked[0] != NULL ? 1 : 0;
}

double ping_elapsed_ms(struct timespec start, struct timespec end)
{
    return ((double)(end.tv_sec - start.tv_sec) * 1000.0) +
           ((double)(end.tv_nsec - start.tv_nsec) / 1e6);
}

const char* ping_socket_hint(int err)
{
    switch (err) {
    case EACCES:
    case EPERM:
        return "unprivileged ICMP is not allowed: set net.ipv4.ping_group_range to include "
               "your group (e.g. sysctl net.ipv4.ping_group_range=\"0 2147483647\")";
    case EAFNOSUPPORT:
        return "socket(): this address family is not supported";
    case EMFILE:
    case ENFILE:
        return "socket(): too many open files";
    case ENOBUFS:
    case ENOMEM:
        return "socket(): out of memory";
    default:
        return "socket(): cannot open an ICMP socket";
    }
}

/* NOLINTEND(readability-identifier-naming,misc-use-internal-linkage) */
