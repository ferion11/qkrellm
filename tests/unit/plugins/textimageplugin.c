/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Text and picture rows for tst_pluginhost ("text-image"). Rows: "text" (TEXT), "image"
 * (IMAGE 16x16), "count" (NUMBER, pushes the round number). INT option `mode` picks what
 * sample() does:
 *   0 set_text(text, "hello") every round     5 set_image_rgba 4x2, stride 20
 *   1 set_text(text, "hello") in round 1 only 6 set_image_png in round 1 only
 *   2 set_text(count, "Ticks") every round    7 bad picture calls (one of each kind)
 *   3 round 1 count "Ticks", round 2 ""       8 push to the text row
 *   4 set_image_png (a 1x1 PNG) every round   9 create also declares invalid rows
 *  10 set_text to row 99, then from a thread  11 set_image_rgba with stride 0x7fffffff
 *  12 the PNG on odd rounds, a 1x1 RGBA on even ones */
#include <qkrellm/plugin.h>

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

/* C plugin naming (snake_case) and exported entry points by design. */
/* NOLINTBEGIN(readability-identifier-naming,misc-use-internal-linkage) */

static const unsigned char ti_png[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48,
    0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00,
    0x00, 0x1f, 0x15, 0xc4, 0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54, 0x78,
    0xda, 0x63, 0xf8, 0xdf, 0xc0, 0xf0, 0x1f, 0x00, 0x06, 0x80, 0x02, 0x7f, 0xcf, 0x12,
    0x09, 0xf1, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
};

typedef struct ti_instance
{
    const qk_host_api* host;
    int64_t mode;
    int32_t text;
    int32_t image;
    int32_t count;
    int rounds;
} ti_instance;

static int32_t ti_add(const qk_host_api* host, const char* key, uint32_t format, uint32_t flags,
                      uint32_t width, uint32_t height)
{
    const qk_row_desc row = {
        .struct_size = sizeof(qk_row_desc),
        .format = format,
        .flags = flags,
        .reserved0 = 0,
        .chart_max = 0.0,
        .label = key,
        .key = key,
        .image_width = width,
        .image_height = height,
    };
    return host->add_row(host->host_ctx, &row);
}

static int32_t ti_create(const qk_host_api* host, const qk_config* config, void** out)
{
    ti_instance* self = calloc(1, sizeof *self);
    if (self == NULL) {
        return QK_ERROR;
    }
    self->host = host;
    if (host->config_int(config, "mode", &self->mode) != QK_OK) {
        self->mode = 0;
    }
    if (self->mode == 9) {
        (void)ti_add(host, "chart-image", QK_FORMAT_IMAGE, QK_ROW_CHART, 16, 16);
        (void)ti_add(host, "empty-image", QK_FORMAT_IMAGE, 0, 0, 16);
        (void)ti_add(host, "huge-image", QK_FORMAT_IMAGE, 0, 257, 16);
        (void)ti_add(host, "sized-number", QK_FORMAT_NUMBER, 0, 16, 16);
        (void)ti_add(host, "chart-text", QK_FORMAT_TEXT, QK_ROW_CHART, 0, 0);
    }
    self->text = ti_add(host, "text", QK_FORMAT_TEXT, 0, 0, 0);
    self->image = ti_add(host, "image", QK_FORMAT_IMAGE, 0, 16, 16);
    self->count = ti_add(host, "count", QK_FORMAT_NUMBER, 0, 0, 0);
    *out = self;
    return QK_OK;
}

static void ti_bad_pictures(const ti_instance* self)
{
    const qk_host_api* h = self->host;
    static const unsigned char not_png[16] = {'G', 'I', 'F', '8', '9', 'a'};
    static unsigned char pixels[2000 * 4];
    h->set_image_png(h->host_ctx, self->text, ti_png, sizeof ti_png); /* not an IMAGE row */
    h->set_image_png(h->host_ctx, self->image, not_png, sizeof not_png);
    unsigned char* big = calloc(1, 2U << 20U); /* 2 MiB, PNG signature: too big */
    if (big != NULL) {
        memcpy(big, ti_png, 8);
        h->set_image_png(h->host_ctx, self->image, big, 2U << 20U);
        free(big);
    }
    /* A tiny PNG declaring 4000 x 4000 pixels (signature + IHDR): decoding would cost
     * 64 MiB, so the host refuses it from the header. */
    static const unsigned char huge_png[33] = {
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44,
        0x52, 0x00, 0x00, 0x0f, 0xa0, 0x00, 0x00, 0x0f, 0xa0, 0x08, 0x06, 0x00, 0x00, 0x00,
    };
    h->set_image_png(h->host_ctx, self->image, huge_png, sizeof huge_png);
    h->set_image_rgba(h->host_ctx, self->image, 0, 0, 0, pixels);
    h->set_image_rgba(h->host_ctx, self->image, 2000, 1, 8000, pixels);
    h->set_image_rgba(h->host_ctx, self->image, 1, 1, 3, pixels);
}

static void* ti_text_from_thread(void* arg)
{
    const ti_instance* self = arg;
    self->host->set_text(self->host->host_ctx, self->text, "from a thread");
    return NULL;
}

static int32_t ti_sample(void* instance)
{
    ti_instance* self = instance;
    const qk_host_api* h = self->host;
    ++self->rounds;
    h->push(h->host_ctx, self->count, (double)self->rounds);
    switch (self->mode) {
    case 0:
        h->set_text(h->host_ctx, self->text, "hello");
        break;
    case 1:
        if (self->rounds == 1) {
            h->set_text(h->host_ctx, self->text, "hello");
        }
        break;
    case 2:
        h->set_text(h->host_ctx, self->count, "Ticks");
        break;
    case 3:
        h->set_text(h->host_ctx, self->count, self->rounds == 1 ? "Ticks" : "");
        break;
    case 4:
        h->set_image_png(h->host_ctx, self->image, ti_png, sizeof ti_png);
        break;
    case 5: {
        unsigned char rgba[20 * 2];
        for (unsigned i = 0; i < sizeof rgba; ++i) {
            rgba[i] = (unsigned char)i;
        }
        h->set_image_rgba(h->host_ctx, self->image, 4, 2, 20, rgba);
        break;
    }
    case 6:
        if (self->rounds == 1) {
            h->set_image_png(h->host_ctx, self->image, ti_png, sizeof ti_png);
        }
        break;
    case 7:
        ti_bad_pictures(self);
        break;
    case 8:
        h->push(h->host_ctx, self->text, 1.0);
        break;
    case 10: {
        h->set_text(h->host_ctx, 99, "nowhere");
        pthread_t other = 0;
        if (pthread_create(&other, NULL, ti_text_from_thread, self) == 0) {
            pthread_join(other, NULL);
        }
        break;
    }
    case 11: {
        static const unsigned char pixel[4] = {1, 2, 3, 4};
        h->set_image_rgba(h->host_ctx, self->image, 1, 1, 0x7fffffffU, pixel);
        break;
    }
    case 12: {
        static const unsigned char pixel[4] = {1, 2, 3, 4};
        if (self->rounds % 2 == 1) {
            h->set_image_png(h->host_ctx, self->image, ti_png, sizeof ti_png);
        } else {
            h->set_image_rgba(h->host_ctx, self->image, 1, 1, 4, pixel);
        }
        break;
    }
    default:
        break;
    }
    return QK_OK;
}

static void ti_destroy(void* instance)
{
    free(instance);
}

static const qk_option ti_mode = {
    .struct_size = sizeof(qk_option),
    .type = QK_OPTION_INT,
    .min = 0,
    .max = 12,
    .key = "mode",
    .label = "What sample() does",
    .default_value = "0",
    .reserved1 = NULL,
};

static const qk_option* const ti_options[] = {
    &ti_mode,
};

static const qk_plugin_descriptor ti_descriptor = {
    .struct_size = sizeof(qk_plugin_descriptor),
    .abi_major = QK_ABI_VERSION_MAJOR,
    .abi_minor = QK_ABI_VERSION_MINOR,
    .reserved0 = 0,
    .id = "test.text-image",
    .name = "Text and image",
    .version = "0",
    .description = "text and picture rows",
    .period_ms = 1000,
    .flags = 0,
    .create = ti_create,
    .sample = ti_sample,
    .destroy = ti_destroy,
    .options = ti_options,
    .option_count = sizeof ti_options / sizeof ti_options[0],
    .reserved1 = 0,
};

QK_DECLARE_PLUGIN_ENTRY(&ti_descriptor)

/* NOLINTEND(readability-identifier-naming,misc-use-internal-linkage) */
