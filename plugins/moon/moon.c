/* SPDX-License-Identifier: GPL-3.0-or-later */
/* moon — the moon's phase, computed from the date (no network): a picture row and a text
 * row ("Moon  64%", "Full"...). Refreshed every hour; the picture is sent only when it
 * changes. Pictures: <plugin dir>/moon/moon-NN.png (32 frames made by tools/moon-frames.py);
 * without them the plugin draws the disc itself (set_image_rgba). Option `southern`:
 * mirrored, as the moon is seen from the southern hemisphere. */
#include "mooncore.h"

#include <qkrellm/plugin.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

/* C plugin naming (snake_case) and exported entry points by design. */
/* NOLINTBEGIN(readability-identifier-naming,misc-use-internal-linkage) */

enum {
    PICTURE_SIDE = 48,         /* logical px of the picture row */
    DRAWN_SIDE = 96,           /* px of the fallback disc (2x: sharp on HiDPI screens) */
    MAX_FRAME_BYTES = 1048576, /* 1 MiB, the host's limit */
    PATH_SIZE = 4096,
    TEXT_SIZE = 32,
};

typedef struct moon
{
    const qk_host_api* host;
    int32_t image;
    int32_t phase;
    int32_t southern;
    int shown_frame; /* -1: no picture sent yet */
    int drawn_logged;
    int has_fixed_time;
    double fixed_time; /* QKRELLM_MOON_TIME (tests): unix seconds, when has_fixed_time */
    char path[PATH_SIZE];
    uint8_t drawn[DRAWN_SIDE * DRAWN_SIDE * 4];
} moon;

static int32_t moon_add(const qk_host_api* host, const char* key, uint32_t format, uint32_t side)
{
    const qk_row_desc row = {
        .struct_size = sizeof(qk_row_desc),
        .format = format,
        .flags = 0,
        .reserved0 = 0,
        .chart_max = 0.0,
        .label = "Moon",
        .key = key,
        .image_width = side,
        .image_height = side,
    };
    return host->add_row(host->host_ctx, &row);
}

static int32_t moon_create(const qk_host_api* host, const qk_config* config, void** out_instance)
{
    if (host == NULL || out_instance == NULL || host->abi_major != QK_ABI_VERSION_MAJOR ||
        !QK_HAS_FIELD(host, qk_host_api, set_image_rgba)) {
        return QK_ERROR;
    }
    moon* self = calloc(1, sizeof *self);
    if (self == NULL) {
        return QK_ERROR;
    }
    self->host = host;
    self->shown_frame = -1;
    if (host->config_bool(config, "southern", &self->southern) != QK_OK) {
        self->southern = 0;
    }
    const char* fixed = getenv("QKRELLM_MOON_TIME"); /* NOLINT(concurrency-mt-unsafe) */
    if (fixed != NULL && fixed[0] != '\0') {
        char* end = NULL;
        const double value = strtod(fixed, &end);
        if (end != NULL && *end == '\0') {
            self->has_fixed_time = 1;
            self->fixed_time = value;
        }
    }
    self->image = moon_add(host, "image", QK_FORMAT_IMAGE, PICTURE_SIDE);
    self->phase = moon_add(host, "phase", QK_FORMAT_TEXT, 0);
    if (self->image < 0 || self->phase < 0) {
        free(self);
        return QK_ERROR;
    }
    *out_instance = self;
    return QK_OK;
}

/* Sends frame `frame` from the plugin's directory; 0 when it cannot be read. */
static int send_frame(moon* self, int frame)
{
    const char* dir = self->host->plugin_dir(self->host->host_ctx);
    snprintf(self->path, sizeof self->path, "%s/moon/moon-%02d.png", dir, frame);
    FILE* file = fopen(self->path, "rbe");
    if (file == NULL) {
        return 0;
    }
    /* Exactly the file's size (a frame is a few KiB): no 1 MiB buffer per frame. */
    struct stat info;
    const int sized =
        fstat(fileno(file), &info) == 0 && info.st_size > 0 && info.st_size <= MAX_FRAME_BYTES;
    const size_t expected = sized ? (size_t)info.st_size : 0;
    uint8_t* data = sized ? malloc(expected) : NULL;
    const size_t size = data != NULL ? fread(data, 1, expected, file) : 0;
    const int ok = data != NULL && size == expected && ferror(file) == 0;
    fclose(file);
    if (ok) {
        self->host->set_image_png(self->host->host_ctx, self->image, data, (uint32_t)size);
    }
    free(data);
    return ok;
}

static int32_t moon_sample(void* instance)
{
    moon* self = instance;
    const double now = self->has_fixed_time ? self->fixed_time : (double)time(NULL);
    const moon_phase phase = moon_phase_at(now);
    char text[TEXT_SIZE];
    moon_text(phase, text, sizeof text);
    self->host->set_text(self->host->host_ctx, self->phase, text);
    const int frame = self->southern ? moon_southern_frame(phase.frame) : phase.frame;
    if (frame != self->shown_frame) {
        if (!send_frame(self, frame)) {
            if (!self->drawn_logged) {
                self->drawn_logged = 1;
                self->host->log(self->host->host_ctx, QK_LOG_INFO,
                                "picture frames not found; drawing the moon");
            }
            moon_phase drawn = phase;
            if (self->southern) { /* the mirror image of the waxing moon is the waning one */
                drawn.waxing = !drawn.waxing;
            }
            moon_draw(drawn, DRAWN_SIDE, self->drawn);
            self->host->set_image_rgba(self->host->host_ctx, self->image, DRAWN_SIDE, DRAWN_SIDE,
                                       DRAWN_SIDE * 4, self->drawn);
        }
        self->shown_frame = frame;
    }
    return QK_OK;
}

static void moon_destroy(void* instance)
{
    free(instance);
}

static const qk_option moon_southern_option = {
    .struct_size = sizeof(qk_option),
    .type = QK_OPTION_BOOL,
    .min = 0,
    .max = 0,
    .key = "southern",
    .label = "Southern hemisphere view",
    .default_value = "false",
    .reserved1 = NULL,
};

static const qk_option* const moon_options[] = {
    &moon_southern_option,
};

static const qk_plugin_descriptor moon_descriptor = {
    .struct_size = sizeof(qk_plugin_descriptor),
    .abi_major = QK_ABI_VERSION_MAJOR,
    .abi_minor = QK_ABI_VERSION_MINOR,
    .reserved0 = 0,
    .id = "io.github.ferion11.qkrellm.moon",
    .name = "Moon phase",
    .version = "1.0",
    .description = "The moon's phase, computed from the date",
    .period_ms = 3600000,
    .flags = 0,
    .create = moon_create,
    .sample = moon_sample,
    .destroy = moon_destroy,
    .options = moon_options,
    .option_count = sizeof moon_options / sizeof moon_options[0],
    .reserved1 = 0,
};

QK_DECLARE_PLUGIN_ENTRY(&moon_descriptor)

/* NOLINTEND(readability-identifier-naming,misc-use-internal-linkage) */
