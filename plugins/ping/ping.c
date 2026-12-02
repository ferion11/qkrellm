/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ping — round-trip time to the configured hosts, one row each, with unprivileged ICMP echo
 * (SOCK_DGRAM + IPPROTO_ICMP/ICMPV6, allowed by net.ipv4.ping_group_range): no setuid, no
 * raw sockets, no spawning ping(8). A QK_PLUGIN_SLOW plugin: name resolution and the wait
 * for replies happen on the thread the host gives it. Every round pings all hosts at once
 * and waits at most `timeout` ms (below the host's 2 s stop wait); a host that does not
 * answer in time shows "--". Names are resolved on the first round, then every 10 minutes;
 * a name that failed is tried again after a minute. A name with IPv4 and IPv6 addresses
 * is pinged on the resolver's first one, or on the other family's when that cannot be sent
 * to (no IPv6 route, ICMPv6 not allowed). */
#include "pingcore.h"

#include <qkrellm/plugin.h>

#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

/* C plugin naming (snake_case) and exported entry points by design. */
/* NOLINTBEGIN(readability-identifier-naming,misc-use-internal-linkage) */

enum {
    RESOLVE_EVERY_S = 600,
    RETRY_FAILED_S = 60,
    NAME_SIZE = 256,
    KEY_SIZE = 48, /* a 31-character key, "-" and the suffix */
    REPLY_SIZE = 128,
};

typedef struct ping_host
{
    char name[NAME_SIZE];
    int32_t row;
    /* Up to two addresses once resolved: the resolver's first, then the first of the other
     * family (tried when the first cannot be sent to). families[k] is 0 when unused. */
    int families[2];
    struct sockaddr_storage addrs[2];
    socklen_t addr_lens[2];
    int family; /* the family pinged this round (replies are matched on it), 0 = none */
    struct timespec resolved_at; /* of the last attempt */
    int attempted;
    int resolve_failed; /* the last attempt failed: retried after RETRY_FAILED_S */
    int failure_logged;
    int waiting; /* an echo of this round is unanswered */
    uint16_t seq;
    struct timespec sent;
} ping_host;

typedef struct ping
{
    const qk_host_api* host;
    ping_host hosts[PING_MAX_HOSTS];
    int count;
    int64_t timeout_ms;
    int sock4;
    int sock6;
    int hint_logged[2]; /* the socket hint was logged: [0] AF_INET, [1] AF_INET6 */
    uint32_t round;
} ping;

static void ping_log(const ping* self, uint32_t level, const char* text)
{
    self->host->log(self->host->host_ctx, level, text);
}

static struct timespec now_monotonic(void)
{
    struct timespec t = {0, 0};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t;
}

static int32_t ping_create(const qk_host_api* host, const qk_config* config, void** out_instance)
{
    if (host == NULL || out_instance == NULL || host->abi_major != QK_ABI_VERSION_MAJOR ||
        !QK_HAS_FIELD(host, qk_host_api, config_list_label)) {
        return QK_ERROR;
    }
    ping* self = calloc(1, sizeof *self);
    if (self == NULL) {
        return QK_ERROR;
    }
    self->host = host;
    self->sock4 = -1;
    self->sock6 = -1;
    if (host->config_int(config, "timeout", &self->timeout_ms) != QK_OK) {
        self->timeout_ms = 1000;
    }
    int32_t wanted = host->config_list_count(config, "hosts");
    if (wanted > PING_MAX_HOSTS) {
        ping_log(self, QK_LOG_WARNING, "more than 16 hosts: only the first 16 are pinged");
        wanted = PING_MAX_HOSTS;
    }
    char keys[PING_MAX_HOSTS][KEY_SIZE];
    for (int32_t i = 0; i < wanted; ++i) {
        const char* name = host->config_list_name(config, "hosts", i);
        const char* label = host->config_list_label(config, "hosts", i);
        if (name == NULL || name[0] == '\0') {
            continue;
        }
        if (strlen(name) >= NAME_SIZE) {
            char text[96];
            snprintf(text, sizeof text, "host name too long (256+ characters): %.32s...", name);
            ping_log(self, QK_LOG_WARNING, text);
            continue;
        }
        ping_host* h = &self->hosts[self->count];
        /* Key unique against the keys already taken (kept in `keys`). */
        char key[KEY_SIZE];
        char base[32];
        (void)ping_row_key(name, base, 32);
        snprintf(key, KEY_SIZE, "%s", base);
        for (int suffix = 2;; ++suffix) {
            int taken = 0;
            for (int k = 0; k < self->count; ++k) {
                taken = taken || strcmp(keys[k], key) == 0;
            }
            if (!taken) {
                break;
            }
            snprintf(key, KEY_SIZE, "%s-%d", base, suffix);
        }
        const qk_row_desc row = {
            .struct_size = sizeof(qk_row_desc),
            .format = QK_FORMAT_MILLISECONDS,
            .flags = QK_ROW_CHART,
            .reserved0 = 0,
            .chart_max = 0.0,
            .label = (label != NULL && label[0] != '\0') ? label : name,
            .key = key,
            .image_width = 0,
            .image_height = 0,
        };
        h->row = host->add_row(host->host_ctx, &row);
        if (h->row < 0) {
            continue;
        }
        memcpy(h->name, name, strlen(name) + 1);
        memcpy(keys[self->count], key, KEY_SIZE);
        ++self->count;
    }
    if (self->count == 0) {
        ping_log(self, QK_LOG_WARNING, "set the hosts to ping (option hosts)");
        free(self);
        return QK_ERROR;
    }
    *out_instance = self;
    return QK_OK;
}

static void resolve(ping* self, ping_host* h, struct timespec now)
{
    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    struct addrinfo* found = NULL;
    const int error = getaddrinfo(h->name, NULL, &hints, &found);
    h->resolved_at = now;
    h->attempted = 1;
    const struct addrinfo* picked[2] = {NULL, NULL};
    if (error != 0 || ping_pick_addresses(found, picked) == 0) {
        h->resolve_failed = 1; /* an earlier address, if any, stays in use */
        if (!h->failure_logged) {
            h->failure_logged = 1;
            char text[NAME_SIZE + 96];
            snprintf(text, sizeof text, "cannot resolve %s: %s", h->name,
                     error != 0 ? gai_strerror(error) : "no address");
            ping_log(self, QK_LOG_INFO, text);
        }
    } else {
        for (int k = 0; k < 2; ++k) {
            h->families[k] = picked[k] != NULL ? picked[k]->ai_family : 0;
            if (picked[k] != NULL) {
                memcpy(&h->addrs[k], picked[k]->ai_addr, picked[k]->ai_addrlen);
                h->addr_lens[k] = picked[k]->ai_addrlen;
            }
        }
        h->resolve_failed = 0;
        h->failure_logged = 0;
    }
    if (found != NULL) {
        freeaddrinfo(found);
    }
}

/* The socket for `family`, opened on first use; -1 (and the hint logged once) when the
 * system refuses unprivileged ICMP. */
static int socket_for(ping* self, int family)
{
    int* fd = family == AF_INET ? &self->sock4 : &self->sock6;
    if (*fd < 0) {
        *fd = socket(family, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC,
                     family == AF_INET ? IPPROTO_ICMP : IPPROTO_ICMPV6);
        int* logged = &self->hint_logged[family == AF_INET ? 0 : 1];
        if (*fd < 0) {
            if (!*logged) {
                *logged = 1;
                ping_log(self, QK_LOG_WARNING, ping_socket_hint(errno));
            }
            return -1;
        }
        *logged = 0; /* explained again if it fails after a success */
    }
    return *fd;
}

/* Reads every queued reply on `fd` and pushes the round-trip time of the hosts it answers. */
static void read_replies(ping* self, int fd, int family)
{
    if (fd < 0) {
        return;
    }
    uint8_t reply[REPLY_SIZE];
    for (;;) {
        const ssize_t got = recv(fd, reply, sizeof reply, MSG_DONTWAIT);
        if (got < 0) {
            return; /* EAGAIN: drained (other errors: nothing more to read now) */
        }
        uint16_t seq = 0;
        if (!ping_parse_reply(reply, (size_t)got, family, &seq)) {
            continue;
        }
        const struct timespec now = now_monotonic();
        for (int i = 0; i < self->count; ++i) {
            ping_host* h = &self->hosts[i];
            if (h->waiting && h->family == family && h->seq == seq) {
                h->waiting = 0;
                self->host->push(self->host->host_ctx, h->row, ping_elapsed_ms(h->sent, now));
            }
        }
    }
}

static int any_waiting(const ping* self)
{
    for (int i = 0; i < self->count; ++i) {
        if (self->hosts[i].waiting) {
            return 1;
        }
    }
    return 0;
}

static int32_t ping_sample(void* instance)
{
    ping* self = instance;
    ++self->round;
    /* Replies that came after the last round's timeout: nobody waits for them any more, so
     * draining the sockets drops them (they must not count for this round). */
    for (int i = 0; i < self->count; ++i) {
        self->hosts[i].waiting = 0;
    }
    if (self->sock4 >= 0) {
        read_replies(self, self->sock4, AF_INET);
    }
    if (self->sock6 >= 0) {
        read_replies(self, self->sock6, AF_INET6);
    }
    /* Resolve first: a slow lookup must not eat the hosts' timeout. */
    const struct timespec resolve_time = now_monotonic();
    for (int i = 0; i < self->count; ++i) {
        ping_host* h = &self->hosts[i];
        const time_t since = resolve_time.tv_sec - h->resolved_at.tv_sec;
        if (!h->attempted || since >= (h->resolve_failed ? RETRY_FAILED_S : RESOLVE_EVERY_S)) {
            resolve(self, h, resolve_time);
        }
    }
    const struct timespec start = now_monotonic();
    for (int i = 0; i < self->count; ++i) {
        ping_host* h = &self->hosts[i];
        h->seq = (uint16_t)(((self->round & 0x0fffU) << 4U) | (uint32_t)i);
        /* The first address; the other family's when its socket or send fails (no route
         * for IPv6, ICMPv6 not allowed...). */
        for (int k = 0; k < 2 && !h->waiting; ++k) {
            h->family = h->families[k];
            if (h->family == 0) {
                break;
            }
            const int fd = socket_for(self, h->family);
            if (fd < 0) {
                continue;
            }
            uint8_t packet[PING_ECHO_SIZE];
            const size_t length = ping_build_echo(packet, sizeof packet, h->family, h->seq);
            h->sent = now_monotonic();
            if (sendto(fd, packet, length, 0, (const struct sockaddr*)&h->addrs[k],
                       h->addr_lens[k]) == (ssize_t)length) {
                h->waiting = 1;
            }
        }
    }
    /* Wait for the replies until every host answered or the timeout passed. */
    while (any_waiting(self)) {
        const double left = (double)self->timeout_ms - ping_elapsed_ms(start, now_monotonic());
        if (left <= 0.0) {
            break;
        }
        struct pollfd fds[2];
        nfds_t n = 0;
        if (self->sock4 >= 0) {
            fds[n].fd = self->sock4;
            fds[n].events = POLLIN;
            fds[n].revents = 0;
            ++n;
        }
        if (self->sock6 >= 0) {
            fds[n].fd = self->sock6;
            fds[n].events = POLLIN;
            fds[n].revents = 0;
            ++n;
        }
        const int ready = poll(fds, n, (int)left + 1);
        if (ready < 0 && errno != EINTR) {
            break;
        }
        for (nfds_t k = 0; k < n; ++k) {
            if (((unsigned)fds[k].revents & (unsigned)POLLIN) != 0U) {
                read_replies(self, fds[k].fd, fds[k].fd == self->sock4 ? AF_INET : AF_INET6);
            }
        }
    }
    return QK_OK; /* hosts that did not answer were not pushed: "--" */
}

static void ping_destroy(void* instance)
{
    ping* self = instance;
    if (self->sock4 >= 0) {
        close(self->sock4);
    }
    if (self->sock6 >= 0) {
        close(self->sock6);
    }
    free(self);
}

static const qk_option ping_options[] = {
    {
        .struct_size = sizeof(qk_option),
        .type = QK_OPTION_STRING_LIST,
        .min = 0,
        .max = 0,
        .key = "hosts",
        .label = "Hosts (name or address, optionally name=label)",
        .default_value = "",
        .reserved1 = NULL,
    },
    {
        .struct_size = sizeof(qk_option),
        .type = QK_OPTION_INT,
        .min = 100,
        .max = 1500, /* a round ends before the host's 2 s stop wait (Apply, quit) */
        .key = "timeout",
        .label = "Timeout (ms)",
        .default_value = "1000",
        .reserved1 = NULL,
    },
};

static const qk_option* const ping_option_list[] = {
    &ping_options[0],
    &ping_options[1],
};

static const qk_plugin_descriptor ping_descriptor = {
    .struct_size = sizeof(qk_plugin_descriptor),
    .abi_major = QK_ABI_VERSION_MAJOR,
    .abi_minor = QK_ABI_VERSION_MINOR,
    .reserved0 = 0,
    .id = "io.github.ferion11.qkrellm.ping",
    .name = "Ping",
    .version = "1.0",
    .description = "Round-trip time to hosts (ICMP echo)",
    .period_ms = 5000,
    .flags = QK_PLUGIN_SLOW,
    .create = ping_create,
    .sample = ping_sample,
    .destroy = ping_destroy,
    .options = ping_option_list,
    .option_count = sizeof ping_option_list / sizeof ping_option_list[0],
    .reserved1 = 0,
};

QK_DECLARE_PLUGIN_ENTRY(&ping_descriptor)

/* NOLINTEND(readability-identifier-naming,misc-use-internal-linkage) */
