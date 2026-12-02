/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Misbehaving plugins for tst_pluginhost, one per VARIANT (compile definition, see
 * CMakeLists.txt for the names):
 *   1 bad-version     major + 1
 *   2 no-entry        no qk_plugin_entry
 *   3 null-sample     sample == NULL
 *   4 create-fails    create returns QK_ERROR
 *   5 no-rows         create declares no row
 *   6 errors          sample: add_row (outside create), push to row 99, returns QK_ERROR
 *   7 newer-minor     minor + 1 (a later 1.x: accepted)
 *   8 reserved        descriptor reserved0 = 1
 *   9 bad-rows        invalid rows (key, flags, reserved0, repeat) + push in create; 1 good
 *  10 null-instance   create returns QK_OK with a NULL instance
 *  11 rows-then-fail  adds a row, then fails
 *  12 null-id         descriptor id == NULL
 *  13 flags           descriptor flags = 0x2 (unknown)
 *  14 thread          sample pushes from another thread, then pushes 1e300 / inf rows
 *  15 options         a broken option schema around one valid INT option "good"
 *  16 old-major       major 0 (a pre-1.0 plugin)
 *  17 larger          descriptor, its row and its option inside bigger structs (a later 1.x)
 *  18 small           descriptor struct_size 8 bytes short of 1.0
 *  19 advisory-flags  descriptor and row set a flag bit 16..31 (advisory: ignored if unknown)
 *  20 tiny            descriptor struct_size 4 (not even abi_major is inside)
 */
#include <qkrellm/plugin.h>

#include <math.h>
#include <pthread.h>
#include <stdlib.h>

/* C plugin naming (snake_case) and exported entry points by design. */
/* NOLINTBEGIN(readability-identifier-naming,misc-use-internal-linkage) */

typedef struct test_instance
{
    const qk_host_api* host;
    int32_t row;
    int32_t big;
    int32_t inf;
} test_instance;

static int32_t add(const qk_host_api* host, const char* key, uint32_t flags, uint32_t reserved)
{
    const qk_row_desc row = {
        .struct_size = sizeof(qk_row_desc),
        .format = QK_FORMAT_HERTZ,
        .flags = flags,
        .reserved0 = reserved,
        .chart_max = 0.0,
        .label = "Test",
        .key = key,
        .image_width = 0,
        .image_height = 0,
    };
    return host->add_row(host->host_ctx, &row);
}

static int32_t test_create(const qk_host_api* host, const qk_config* config, void** out)
{
    (void)config;
    if (VARIANT == 4) {
        return QK_ERROR;
    }
    if (VARIANT == 10) {
        *out = NULL;
        return QK_OK;
    }
    test_instance* self = calloc(1, sizeof *self);
    if (self == NULL) {
        return QK_ERROR;
    }
    self->host = host;
    self->row = -1;
    if (VARIANT == 9) {
        (void)add(host, "Bad Key", QK_ROW_CHART, 0);
        (void)add(host, NULL, 0, 0);
        (void)add(host, "flags", 0x80U, 0);
        (void)add(host, "reserved", 0, 7);
        self->row = add(host, "good", QK_ROW_CHART, 0);
        (void)add(host, "good", 0, 0);              /* repeated key */
        host->push(host->host_ctx, self->row, 1.0); /* not inside sample(): ignored */
    } else if (VARIANT == 14) {
        self->row = add(host, "test", 0, 0);
        self->big = add(host, "big", 0, 0);
        self->inf = add(host, "inf", 0, 0);
    } else if (VARIANT == 17) {
        /* A row description from a later 1.x: bigger, with a field this host does not know. */
        struct
        {
            qk_row_desc base;
            uint64_t future;
        } const larger = {
            .base =
                {
                    .struct_size = sizeof larger,
                    .format = QK_FORMAT_NUMBER,
                    .flags = 0,
                    .reserved0 = 0,
                    .chart_max = 0.0,
                    .label = "Larger",
                    .key = "larger",
                    .image_width = 0,
                    .image_height = 0,
                },
            .future = 42,
        };
        self->row = host->add_row(host->host_ctx, &larger.base);
    } else if (VARIANT == 19) {
        self->row = add(host, "test", QK_ROW_CHART | 0x10000U, 0);
    } else if (VARIANT != 5) {
        self->row = add(host, "test", QK_ROW_CHART, 0);
    }
    if (VARIANT == 11) {
        free(self);
        return QK_ERROR;
    }
    *out = self;
    return QK_OK;
}

static void* push_from_thread(void* arg)
{
    test_instance* self = arg;
    self->host->push(self->host->host_ctx, self->row, 5.0);
    return NULL;
}

static int32_t test_sample(void* instance)
{
    test_instance* self = instance;
    if (VARIANT == 6) {
        (void)add(self->host, "late", 0, 0);
        self->host->push(self->host->host_ctx, 99, 1.0);
        return QK_ERROR;
    }
    if (VARIANT == 14) {
        pthread_t thread = 0;
        if (pthread_create(&thread, NULL, push_from_thread, self) == 0) {
            pthread_join(thread, NULL);
        }
        self->host->push(self->host->host_ctx, self->big, 1e300);
        self->host->push(self->host->host_ctx, self->inf, (double)INFINITY);
        return QK_OK;
    }
    self->host->push(self->host->host_ctx, self->row, 1.0);
    return QK_OK;
}

static void test_destroy(void* instance)
{
    free(instance);
}

static const qk_option test_options[] = {
    {
        .struct_size = sizeof(qk_option),
        .type = QK_OPTION_INT,
        .min = 0,
        .max = 9,
        .key = NULL,
        .label = "no key",
        .default_value = "1",
        .reserved1 = NULL,
    },
    {
        .struct_size = sizeof(qk_option),
        .type = QK_OPTION_INT,
        .min = 0,
        .max = 9,
        .key = "good",
        .label = "Good",
        .default_value = "3",
        .reserved1 = NULL,
    },
    {
        .struct_size = sizeof(qk_option),
        .type = QK_OPTION_BOOL,
        .min = 0,
        .max = 0,
        .key = "good",
        .label = "repeated",
        .default_value = "true",
        .reserved1 = NULL,
    },
    {
        .struct_size = sizeof(qk_option),
        .type = QK_OPTION_INT,
        .min = 0,
        .max = 9,
        .key = "range",
        .label = "default out of range",
        .default_value = "10",
        .reserved1 = NULL,
    },
    {
        .struct_size = sizeof(qk_option),
        .type = 99,
        .min = 0,
        .max = 0,
        .key = "kind",
        .label = "unknown type",
        .default_value = "",
        .reserved1 = NULL,
    },
    {
        .struct_size = sizeof(qk_option),
        .type = QK_OPTION_INT,
        .min = 1,
        .max = 60,
        .key = "interval",
        .label = "reserved",
        .default_value = "5",
        .reserved1 = NULL,
    },
};

/* A newer, bigger option (a later minor version): the host reads what it knows. */
typedef struct test_big_option
{
    qk_option base;
    const char* extra;
} test_big_option;

static const test_big_option test_big = {
    .base =
        {
            .struct_size = sizeof(test_big_option),
            .type = QK_OPTION_BOOL,
            .min = 0,
            .max = 0,
            .key = "big",
            .label = "Big",
            .default_value = "true",
            .reserved1 = NULL,
        },
    .extra = "ignored by this host",
};

static const qk_option test_more[] = {
    {
        .struct_size = sizeof(qk_option),
        .type = QK_OPTION_BOOL,
        .min = 1,
        .max = 0,
        .key = "flag",
        .label = "min set on a bool",
        .default_value = "true",
        .reserved1 = NULL,
    },
    {
        .struct_size = sizeof(qk_option),
        .type = QK_OPTION_STRING,
        .min = 0,
        .max = 0,
        .key = "qkColor",
        .label = "host prefix",
        .default_value = "",
        .reserved1 = NULL,
    },
    {
        .struct_size = sizeof(qk_option),
        .type = QK_OPTION_INT,
        .min = 0,
        .max = 5000000000LL,
        .key = "huge",
        .label = "beyond int32",
        .default_value = "1",
        .reserved1 = NULL,
    },
};

static const qk_option* const test_option_list[] = {
    &test_options[0], &test_options[1], &test_options[2], &test_options[3], &test_options[4],
    &test_options[5], &test_more[0],    &test_more[1],    &test_more[2],    &test_big.base,
};

static const qk_option* const test_larger_options[] = {
    &test_big.base,
};

/* The descriptor inside a bigger struct: variant 17 says so in struct_size (a later 1.x). */
typedef struct test_wrapped
{
    qk_plugin_descriptor base;
    uint64_t future;
} test_wrapped;

static const test_wrapped test_descriptor = {
    .base =
        {
            .struct_size = VARIANT == 17   ? sizeof(test_wrapped)
                           : VARIANT == 18 ? sizeof(qk_plugin_descriptor) - 8
                           : VARIANT == 20 ? 4
                                           : sizeof(qk_plugin_descriptor),
            .abi_major = VARIANT == 1    ? QK_ABI_VERSION_MAJOR + 1
                         : VARIANT == 16 ? 0
                                         : QK_ABI_VERSION_MAJOR,
            .abi_minor = VARIANT == 7 ? QK_ABI_VERSION_MINOR + 1 : QK_ABI_VERSION_MINOR,
            .reserved0 = VARIANT == 8 ? 1 : 0,
            .id = VARIANT == 12 ? NULL : "test.plugin",
            .name = "Test",
            .version = "0",
            .description = "test",
            .period_ms = 2500,
            .flags = VARIANT == 13 ? 0x2U : (VARIANT == 19 ? 0x10000U : 0),
            .create = test_create,
            .sample = VARIANT == 3 ? NULL : test_sample,
            .destroy = test_destroy,
            .options =
                VARIANT == 15 ? test_option_list : (VARIANT == 17 ? test_larger_options : NULL),
            .option_count = VARIANT == 15   ? sizeof test_option_list / sizeof test_option_list[0]
                            : VARIANT == 17 ? 1
                                            : 0,
            .reserved1 = 0,
        },
    .future = 0,
};

#if VARIANT != 2
QK_DECLARE_PLUGIN_ENTRY(&test_descriptor.base)
#else
/* No entry point; keep the descriptor referenced so the compiler does not complain. */
QK_PLUGIN_EXPORT const qk_plugin_descriptor* not_the_entry(void);
QK_PLUGIN_EXPORT const qk_plugin_descriptor* not_the_entry(void)
{
    return &test_descriptor.base;
}
#endif

/* NOLINTEND(readability-identifier-naming,misc-use-internal-linkage) */
