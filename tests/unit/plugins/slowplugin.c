/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A QK_PLUGIN_SLOW test plugin for tst_pluginhost ("slow").
 * Options: delayMs (INT 0..60000) — sample() sleeps that long first; foreignPush (BOOL) —
 * sample() also pushes from a thread of its own (the host must ignore it); image (BOOL) —
 * sample() also sends a 2x2 RGBA picture to the "picture" row.
 * Rows: "value" = the round counter, "thread" = 1 when sample() runs on another thread than
 * create(). */
#include <qkrellm/plugin.h>

#include <pthread.h>
#include <stdlib.h>
#include <time.h>

/* C plugin naming (snake_case) and exported entry points by design. */
/* NOLINTBEGIN(readability-identifier-naming,misc-use-internal-linkage) */

typedef struct slow_instance
{
    const qk_host_api* host;
    pthread_t creator;
    int64_t delay_ms;
    int32_t foreign_push;
    int32_t send_image;
    int32_t picture;
    int32_t value;
    int32_t thread;
    double rounds;
} slow_instance;

static int32_t slow_add(const qk_host_api* host, const char* key)
{
    const qk_row_desc row = {
        .struct_size = sizeof(qk_row_desc),
        .format = QK_FORMAT_NUMBER,
        .flags = QK_ROW_CHART,
        .reserved0 = 0,
        .chart_max = 0.0,
        .label = key,
        .key = key,
        .image_width = 0,
        .image_height = 0,
    };
    return host->add_row(host->host_ctx, &row);
}

static int32_t slow_create(const qk_host_api* host, const qk_config* config, void** out)
{
    slow_instance* self = calloc(1, sizeof *self);
    if (self == NULL) {
        return QK_ERROR;
    }
    self->host = host;
    self->creator = pthread_self();
    if (host->config_int(config, "delayMs", &self->delay_ms) != QK_OK) {
        self->delay_ms = 0;
    }
    if (host->config_bool(config, "foreignPush", &self->foreign_push) != QK_OK) {
        self->foreign_push = 0;
    }
    if (host->config_bool(config, "image", &self->send_image) != QK_OK) {
        self->send_image = 0;
    }
    self->value = slow_add(host, "value");
    self->thread = slow_add(host, "thread");
    const qk_row_desc picture = {
        .struct_size = sizeof(qk_row_desc),
        .format = QK_FORMAT_IMAGE,
        .flags = 0,
        .reserved0 = 0,
        .chart_max = 0.0,
        .label = "picture",
        .key = "picture",
        .image_width = 2,
        .image_height = 2,
    };
    self->picture = host->add_row(host->host_ctx, &picture);
    *out = self;
    return QK_OK;
}

static void* slow_foreign(void* arg)
{
    slow_instance* self = arg;
    self->host->push(self->host->host_ctx, self->value, -1.0);
    return NULL;
}

static int32_t slow_sample(void* instance)
{
    slow_instance* self = instance;
    if (self->delay_ms > 0) {
        const struct timespec delay = {
            .tv_sec = (time_t)(self->delay_ms / 1000),
            .tv_nsec = (long)(self->delay_ms % 1000) * 1000000L,
        };
        nanosleep(&delay, NULL);
    }
    if (self->foreign_push) {
        pthread_t other = 0;
        if (pthread_create(&other, NULL, slow_foreign, self) == 0) {
            pthread_join(other, NULL);
        }
    }
    if (self->send_image) {
        static const unsigned char pixels[16] = {255, 0, 0,   255, 0,   255, 0,   255,
                                                 0,   0, 255, 255, 255, 255, 255, 255};
        self->host->set_image_rgba(self->host->host_ctx, self->picture, 2, 2, 8, pixels);
    }
    self->rounds += 1.0;
    self->host->push(self->host->host_ctx, self->value, self->rounds);
    self->host->push(self->host->host_ctx, self->thread,
                     pthread_equal(pthread_self(), self->creator) ? 0.0 : 1.0);
    return QK_OK;
}

static void slow_destroy(void* instance)
{
    free(instance);
}

static const qk_option slow_delay = {
    .struct_size = sizeof(qk_option),
    .type = QK_OPTION_INT,
    .min = 0,
    .max = 60000,
    .key = "delayMs",
    .label = "Delay (ms)",
    .default_value = "0",
    .reserved1 = NULL,
};

static const qk_option slow_foreign_option = {
    .struct_size = sizeof(qk_option),
    .type = QK_OPTION_BOOL,
    .min = 0,
    .max = 0,
    .key = "foreignPush",
    .label = "Push from a thread of its own",
    .default_value = "false",
    .reserved1 = NULL,
};

static const qk_option slow_image_option = {
    .struct_size = sizeof(qk_option),
    .type = QK_OPTION_BOOL,
    .min = 0,
    .max = 0,
    .key = "image",
    .label = "Send a picture",
    .default_value = "false",
    .reserved1 = NULL,
};

static const qk_option* const slow_options[] = {
    &slow_delay,
    &slow_foreign_option,
    &slow_image_option,
};

static const qk_plugin_descriptor slow_descriptor = {
    .struct_size = sizeof(qk_plugin_descriptor),
    .abi_major = QK_ABI_VERSION_MAJOR,
    .abi_minor = QK_ABI_VERSION_MINOR,
    .reserved0 = 0,
    .id = "test.slow",
    .name = "Slow",
    .version = "0",
    .description = "slow test plugin",
    .period_ms = 1000,
    .flags = QK_PLUGIN_SLOW,
    .create = slow_create,
    .sample = slow_sample,
    .destroy = slow_destroy,
    .options = slow_options,
    .option_count = sizeof slow_options / sizeof slow_options[0],
    .reserved1 = 0,
};

QK_DECLARE_PLUGIN_ENTRY(&slow_descriptor)

/* NOLINTEND(readability-identifier-naming,misc-use-internal-linkage) */
