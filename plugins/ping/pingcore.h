/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Pure helpers of the ping plugin: row keys, ICMP echo packets and replies. No I/O. */
#ifndef QKRELLM_PING_CORE_H
#define QKRELLM_PING_CORE_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

struct addrinfo;

#ifdef __cplusplus
extern "C" {
#endif

/* NOLINTNEXTLINE(cppcoreguidelines-use-enum-class): a C header */
enum {
    PING_MAX_HOSTS = 16,
    /* Bytes of an echo request: the 8-byte ICMP header and an 8-byte payload. */
    PING_ECHO_SIZE = 16,
};

/* Row key from a host name: lowercase, every character outside [a-z0-9] becomes '-', at
 * most 31 characters; "" gives "host". Returns the length written (`out` has `size` bytes,
 * NUL-terminated; size >= 1). */
size_t ping_row_key(const char* name, char* out, size_t size);

/* An ICMP (AF_INET, type 8) or ICMPv6 (AF_INET6, type 128) echo request with id and
 * checksum 0 (the kernel fills both on ping sockets) and sequence `seq`. Returns its length,
 * or 0 when `size` is too small or the family is neither. */
size_t ping_build_echo(uint8_t* buf, size_t size, int family, uint16_t seq);

/* 1 and *seq when `buf` holds an echo reply (type 0 for AF_INET, 129 for AF_INET6) of at
 * least 8 bytes, else 0. */
int ping_parse_reply(const uint8_t* buf, size_t len, int family, uint16_t* seq);

/* From a getaddrinfo() list: picked[0] = the first AF_INET/AF_INET6 entry whose address fits
 * a sockaddr_storage, picked[1] = the first such entry of the other family (NULL if none).
 * Returns how many were picked (0..2). */
int ping_pick_addresses(const struct addrinfo* list, const struct addrinfo* picked[2]);

/* Milliseconds from `start` to `end`. */
double ping_elapsed_ms(struct timespec start, struct timespec end);

/* Explanation of a socket() failure (static text): EACCES/EPERM name the
 * net.ipv4.ping_group_range sysctl, anything else "socket(): <reason>". */
const char* ping_socket_hint(int err);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* QKRELLM_PING_CORE_H */
