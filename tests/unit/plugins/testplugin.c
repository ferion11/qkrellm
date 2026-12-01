/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Misbehaving plugins for tst_pluginhost, one per VARIANT (compile definition):
 *   1 bad-version   2 no-entry   3 null-sample   4 create-fails   5 no-rows   6 errors */
#include <qkrellm/plugin.h>

#include <stdlib.h>

/* C plugin naming (snake_case) and exported entry points by design. */
/* NOLINTBEGIN(readability-identifier-naming,misc-use-internal-linkage) */

typedef struct test_instance
{
    const qk_host_api* host;
    int32_t row;
} test_instance;

static qk_status test_create(const qk_host_api* host, const qk_config* config, void** out)
{
    (void)config;
    if (VARIANT == 4) {
        return QK_ERROR;
    }
    test_instance* self = calloc(1, sizeof *self);
    if (self == NULL) {
        return QK_ERROR;
    }
    self->host = host;
    self->row = -1;
    if (VARIANT != 5) {
        const qk_row_desc row = {
            .struct_size = sizeof(qk_row_desc),
            .format = QK_FORMAT_HERTZ,
            .flags = QK_ROW_CHART,
            .reserved0 = 0,
            .label = "Test",
            .chart_max = 0.0,
        };
        self->row = host->add_row(host->host_ctx, &row);
    }
    *out = self;
    return QK_OK;
}

static qk_status test_sample(void* instance)
{
    test_instance* self = instance;
    if (VARIANT == 6) {
        self->host->push(self->host->host_ctx, 99, 1.0); /* unknown row: ignored */
        return QK_ERROR;
    }
    self->host->push(self->host->host_ctx, self->row, 1.0);
    return QK_OK;
}

static void test_destroy(void* instance)
{
    free(instance);
}

static const qk_plugin_descriptor test_descriptor = {
    .struct_size = sizeof(qk_plugin_descriptor),
    .abi_major = VARIANT == 1 ? QK_ABI_VERSION_MAJOR + 1 : QK_ABI_VERSION_MAJOR,
    .abi_minor = QK_ABI_VERSION_MINOR,
    .reserved0 = 0,
    .id = "test.plugin",
    .name = "Test",
    .version = "0",
    .description = "test",
    .period_ms = 2500,
    .flags = 0,
    .create = test_create,
    .sample = VARIANT == 3 ? NULL : test_sample,
    .destroy = test_destroy,
};

#if VARIANT != 2
QK_DECLARE_PLUGIN_ENTRY(&test_descriptor)
#else
/* No entry point; keep the descriptor referenced so the compiler does not complain. */
QK_PLUGIN_EXPORT const qk_plugin_descriptor* not_the_entry(void);
QK_PLUGIN_EXPORT const qk_plugin_descriptor* not_the_entry(void)
{
    return &test_descriptor;
}
#endif
/* NOLINTEND(readability-identifier-naming,misc-use-internal-linkage) */
