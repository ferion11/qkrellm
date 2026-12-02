/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Minimal plugin in plain C11: proves the public ABI is usable without C++ or Qt.
 * One row, "Hello", counting its samples in steps of the option "step" (default 1). */
#include <qkrellm/plugin.h>

#include <stdio.h>
#include <stdlib.h>

typedef struct hello_instance
{
    const qk_host_api* host;
    int32_t row;
    double count;
    double step;
} hello_instance;

static const qk_option hello_options[] = {
    {
        .struct_size = sizeof(qk_option),
        .type = QK_OPTION_INT,
        .min = 1,
        .max = 100,
        .key = "step",
        .label = "Count in steps of",
        .default_value = "1",
        .reserved1 = NULL,
    },
};

static const qk_option* const hello_option_list[] = {&hello_options[0]};

static int32_t hello_create(const qk_host_api* host, const qk_config* config, void** out_instance)
{
    if (host == NULL || out_instance == NULL || host->abi_major != QK_ABI_VERSION_MAJOR ||
        !QK_HAS_FIELD(host, qk_host_api, config_list_label)) {
        return QK_ERROR;
    }
    hello_instance* self = calloc(1, sizeof *self);
    if (self == NULL) {
        return QK_ERROR;
    }
    self->host = host;
    int64_t step = 1;
    self->step = host->config_int(config, "step", &step) == QK_OK ? (double)step : 1.0;
    const qk_row_desc row = {
        .struct_size = sizeof(qk_row_desc),
        .format = QK_FORMAT_NUMBER,
        .flags = 0,
        .reserved0 = 0,
        .chart_max = 0.0,
        .label = "Hello",
        .key = "count",
        .image_width = 0,
        .image_height = 0,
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
    if (self->count == 0.0 && self->step != 1.0 &&
        QK_HAS_FIELD(self->host, qk_host_api, set_text)) {
        /* How to use a host function: check it is there first. set_text came with 1.0, so
         * every 1.x host has it; a function from a later 1.N needs this check on older
         * hosts. The label shows the step ("Hello +5"); the host keeps it. */
        char label[16];
        snprintf(label, sizeof label, "Hello +%d", (int)self->step);
        self->host->set_text(self->host->host_ctx, self->row, label);
    }
    self->count += self->step;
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
    .options = hello_option_list,
    .option_count = sizeof hello_option_list / sizeof hello_option_list[0],
    .reserved1 = 0,
};

QK_DECLARE_PLUGIN_ENTRY(&hello_descriptor)
