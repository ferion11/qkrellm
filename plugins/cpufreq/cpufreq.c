/* SPDX-License-Identifier: GPL-3.0-or-later */
/* cpufreq: current CPU frequency, averaged per core type.
 * Hybrid CPUs (Intel P/E cores) list their cores in /sys/devices/cpu_core/cpus and
 * /sys/devices/cpu_atom/cpus: one row each, "P-cores" and "E-cores". Otherwise one row,
 * "CPU", over /sys/devices/system/cpu/present. Per CPU the plugin reads
 * cpufreq/cpuinfo_avg_freq (kernel >= 6.13: average over the last interval) or, without
 * it, cpufreq/scaling_cur_freq; both in kHz. The charts use a fixed scale: the highest
 * cpufreq/cpuinfo_max_freq of the group (automatic when unknown). Files are opened once and re-read
 * with pread; sample() does not allocate. The root ("/sys") can be moved with QKRELLM_CPUFREQ_SYSFS
 * (tests). */
#include <qkrellm/plugin.h>

#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { MAX_CPUS = 4096, MAX_GROUPS = 2, PATH_LEN = 512 };

typedef struct group
{
    int32_t row;
    int* fds; /* one per CPU of the group; -1 = no frequency file */
    int count;
} group;

typedef struct cpufreq
{
    const qk_host_api* host;
    group groups[MAX_GROUPS];
    int group_count;
} cpufreq;

static const char* sysfs_root(void)
{
    const char* root = getenv("QKRELLM_CPUFREQ_SYSFS");
    return root != NULL && root[0] != '\0' ? root : "/sys";
}

/* Reads a small text file into `buf` (NUL-terminated); 0 on success. */
static int read_text(const char* path, char* buf, size_t size)
{
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }
    const ssize_t n = pread(fd, buf, size - 1, 0);
    close(fd);
    if (n <= 0) {
        return -1;
    }
    buf[n] = '\0';
    return 0;
}

/* Parses a kernel CPU list ("0-11", "0-3,8-11", "5") into `cpus` (sorted as listed).
 * Returns the count, or -1 when the text is not a CPU list. */
static int parse_cpu_list(const char* text, int* cpus, int max)
{
    int count = 0;
    const char* p = text;
    while (*p != '\0' && *p != '\n') {
        char* end = NULL;
        const long first = strtol(p, &end, 10);
        if (end == p || first < 0 || first >= MAX_CPUS) {
            return -1;
        }
        long last = first;
        p = end;
        if (*p == '-') {
            ++p;
            last = strtol(p, &end, 10);
            if (end == p || last < first || last >= MAX_CPUS) {
                return -1;
            }
            p = end;
        }
        for (long cpu = first; cpu <= last && count < max; ++cpu) {
            cpus[count++] = (int)cpu;
        }
        if (*p == ',') {
            ++p;
        } else if (*p != '\0' && *p != '\n') {
            return -1;
        }
    }
    return count;
}

/* The CPUs listed in <root>/<relative>, or -1. */
static int read_cpu_list(const char* relative, int* cpus, int max)
{
    char path[PATH_LEN];
    char text[4096];
    snprintf(path, sizeof path, "%s/%s", sysfs_root(), relative);
    if (read_text(path, text, sizeof text) != 0) {
        return -1;
    }
    return parse_cpu_list(text, cpus, max);
}

static int open_frequency(int cpu)
{
    static const char* const files[] = {"cpuinfo_avg_freq", "scaling_cur_freq"};
    for (size_t i = 0; i < sizeof files / sizeof files[0]; ++i) {
        char path[PATH_LEN];
        snprintf(path, sizeof path, "%s/devices/system/cpu/cpu%d/cpufreq/%s", sysfs_root(), cpu,
                 files[i]);
        const int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd >= 0) {
            return fd;
        }
    }
    return -1;
}

static void close_groups(cpufreq* self)
{
    for (int g = 0; g < self->group_count; ++g) {
        for (int i = 0; i < self->groups[g].count; ++i) {
            if (self->groups[g].fds[i] >= 0) {
                close(self->groups[g].fds[i]);
            }
        }
        free(self->groups[g].fds);
    }
    self->group_count = 0;
}

/* The highest cpuinfo_max_freq of `cpus`, in Hz; 0 when none is readable. */
static double max_frequency(const int* cpus, int count)
{
    double max = 0.0;
    for (int i = 0; i < count; ++i) {
        char path[PATH_LEN];
        char text[32];
        snprintf(path, sizeof path, "%s/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq",
                 sysfs_root(), cpus[i]);
        if (read_text(path, text, sizeof text) == 0) {
            const double hz = strtod(text, NULL) * 1000.0;
            max = hz > max ? hz : max;
        }
    }
    return max;
}

/* Adds a row `key`/`label` for `cpus`; 0 on success. */
static int add_group(cpufreq* self, const char* key, const char* label, const int* cpus, int count)
{
    group* g = &self->groups[self->group_count];
    g->fds = malloc((size_t)count * sizeof *g->fds);
    if (g->fds == NULL) {
        return -1;
    }
    g->count = count;
    for (int i = 0; i < count; ++i) {
        g->fds[i] = open_frequency(cpus[i]);
    }
    ++self->group_count;
    const qk_row_desc row = {
        .struct_size = sizeof(qk_row_desc),
        .format = QK_FORMAT_HERTZ,
        .flags = QK_ROW_CHART,
        .reserved0 = 0,
        .chart_max = max_frequency(cpus, count),
        .label = label,
        .key = key,
    };
    g->row = self->host->add_row(self->host->host_ctx, &row);
    return g->row >= 0 ? 0 : -1;
}

static int32_t cpufreq_create(const qk_host_api* host, const qk_config* config, void** out_instance)
{
    (void)config;
    if (host == NULL || out_instance == NULL || host->abi_major != QK_ABI_VERSION_MAJOR ||
        !QK_HAS_FIELD(host, qk_host_api, plugin_dir)) {
        return QK_ERROR;
    }
    cpufreq* self = calloc(1, sizeof *self);
    int* cpus = malloc(MAX_CPUS * sizeof *cpus);
    if (self == NULL || cpus == NULL) {
        free(self);
        free(cpus);
        return QK_ERROR;
    }
    self->host = host;
    int ok = 0;
    const int performance = read_cpu_list("devices/cpu_core/cpus", cpus, MAX_CPUS);
    if (performance > 0) {
        int* efficiency = malloc(MAX_CPUS * sizeof *efficiency);
        const int count =
            efficiency != NULL ? read_cpu_list("devices/cpu_atom/cpus", efficiency, MAX_CPUS) : -1;
        if (count > 0) {
            ok = add_group(self, "p-cores", "P-cores", cpus, performance) == 0 &&
                 add_group(self, "e-cores", "E-cores", efficiency, count) == 0;
        }
        free(efficiency);
    }
    if (self->group_count == 0) { /* not hybrid (or unreadable): every present CPU */
        const int count = read_cpu_list("devices/system/cpu/present", cpus, MAX_CPUS);
        ok = count > 0 && add_group(self, "cpu", "CPU", cpus, count) == 0;
    }
    free(cpus);
    if (!ok) {
        host->log(host->host_ctx, QK_LOG_WARNING, "cannot read the CPU lists in sysfs");
        close_groups(self);
        free(self);
        return QK_ERROR;
    }
    *out_instance = self;
    return QK_OK;
}

/* kHz from an open cpufreq file, or -1. */
static long long read_khz(int fd)
{
    char buf[32];
    const ssize_t n = pread(fd, buf, sizeof buf - 1, 0);
    if (n <= 0) {
        return -1;
    }
    buf[n] = '\0';
    char* end = NULL;
    const long long khz = strtoll(buf, &end, 10);
    return end != buf && khz >= 0 ? khz : -1;
}

static int32_t cpufreq_sample(void* instance)
{
    cpufreq* self = instance;
    for (int g = 0; g < self->group_count; ++g) {
        const group* grp = &self->groups[g];
        double sum = 0.0;
        int count = 0;
        for (int i = 0; i < grp->count; ++i) {
            const long long khz = grp->fds[i] >= 0 ? read_khz(grp->fds[i]) : -1;
            if (khz >= 0) { /* offline or unreadable CPUs are left out */
                sum += (double)khz;
                ++count;
            }
        }
        self->host->push(self->host->host_ctx, grp->row,
                         count > 0 ? sum / count * 1000.0 : (double)NAN);
    }
    return QK_OK;
}

static void cpufreq_destroy(void* instance)
{
    cpufreq* self = instance;
    close_groups(self);
    free(self);
}

static const qk_plugin_descriptor cpufreq_descriptor = {
    .struct_size = sizeof(qk_plugin_descriptor),
    .abi_major = QK_ABI_VERSION_MAJOR,
    .abi_minor = QK_ABI_VERSION_MINOR,
    .reserved0 = 0,
    .id = "io.github.ferion11.qkrellm.cpufreq",
    .name = "CPU frequency",
    .version = "0.1.0",
    .description = "CPU frequency (P-cores and E-cores on hybrid CPUs)",
    .period_ms = 1000,
    .flags = 0,
    .create = cpufreq_create,
    .sample = cpufreq_sample,
    .destroy = cpufreq_destroy,
    .options = NULL,
    .option_count = 0,
    .reserved1 = 0,
};

QK_DECLARE_PLUGIN_ENTRY(&cpufreq_descriptor)
