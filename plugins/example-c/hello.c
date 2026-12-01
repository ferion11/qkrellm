/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Minimal plugin in plain C11: proves the public ABI is usable without C++ or Qt.
 * One row, "Hello", showing how many times it has been sampled. */
#include <qkrellm/plugin.h>

#include <stdlib.h>

typedef struct hello_instance
{
    const qk_host_api* host;
    int32_t row;
    double count;
} hello_instance;

static int32_t hello_create(const qk_host_api* host, const qk_config* config, void** out_instance)
{
    (void)config;
    if (host == NULL || out_instance == NULL || host->abi_major != QK_ABI_VERSION_MAJOR ||
        !QK_HAS_FIELD(host, qk_host_api, plugin_dir)) {
        return QK_ERROR;
    }
    hello_instance* self = calloc(1, sizeof *self);
    if (self == NULL) {
        return QK_ERROR;
    }
    self->host = host;
    const qk_row_desc row = {
        .struct_size = sizeof(qk_row_desc),
        .format = QK_FORMAT_NUMBER,
        .flags = 0,
        .reserved0 = 0,
        .chart_max = 0.0,
        .label = "Hello",
        .key = "count",
    };
    self->row = host->add_row(host->host_ctx, &row);
    if (self->row < 0) {
        free(self);
        return QK_ERROR;
    }
    host->log(host->host_ctx, QK_LOG_INFO, "example-hello: created");
    *out_instance = self;
    return QK_OK;
}

static int32_t hello_sample(void* instance)
{
    hello_instance* self = instance;
    self->count += 1.0;
    self->host->push(self->host->host_ctx, self->row, self->count);
    return QK_OK;
}

static void hello_destroy(void* instance)
{
    free(instance);
}

static const qk_plugin_descriptor hello_descriptor = {
    .struct_size = sizeof(qk_plugin_descriptor),
    .abi_major = QK_ABI_VERSION_MAJOR,
    .abi_minor = QK_ABI_VERSION_MINOR,
    .reserved0 = 0,
    .id = "io.github.ferion11.qkrellm.example-hello",
    .name = "Example: hello",
    .version = "0.2.0",
    .description = "Counts its samples (example plugin)",
    .period_ms = 1000,
    .flags = 0,
    .create = hello_create,
    .sample = hello_sample,
    .destroy = hello_destroy,
};

QK_DECLARE_PLUGIN_ENTRY(&hello_descriptor)
