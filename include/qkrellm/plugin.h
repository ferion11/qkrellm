/* SPDX-License-Identifier: GPL-3.0-or-later WITH AdditionRef-qkrellm-plugin-exception */
/*
 * qkrellm plugin ABI — public C interface.
 *
 * STATUS: v1.0 — stable. From here on the ABI only grows compatibly (minor versions);
 * an incompatible change would be major 2, with an ADR. See docs/plugin-api.md.
 *
 * Rules (enforced by tests/abi and include/qkrellm/AGENTS.md):
 *  - Pure C11, no Qt, no C++ types. Plugins never link Qt; the host does all drawing.
 *  - Every struct starts with `uint32_t struct_size` and is append-only: never reorder,
 *    remove or change the type of an existing field. Readers must check QK_HAS_FIELD
 *    before touching a field added in a later minor version.
 *  - Adding a field/function  -> bump QK_ABI_VERSION_MINOR; mark it "since 1.N".
 *  - Any incompatible change  -> bump QK_ABI_VERSION_MAJOR (the host refuses other majors).
 *  - A 1.x host loads any 1.x plugin: it needs struct_size >= the 1.0 size and ignores
 *    what follows. A plugin built for a later minor checks QK_HAS_FIELD(host, qk_host_api,
 *    ...) before calling host functions added after the host it runs in.
 *  - Exceptions, longjmp and Qt objects must never cross this boundary.
 *  - Enums name values only: struct fields and function signatures use fixed-width integers
 *    (an enum's size depends on compiler flags such as -fshort-enums).
 *  - In structs, 8-byte scalars come before pointers, so offsets match on 32- and 64-bit.
 */
#ifndef QKRELLM_PLUGIN_H
#define QKRELLM_PLUGIN_H

#include <stddef.h>
#include <stdint.h>

/* This is a C ABI: macros, unscoped enums, snake_case and (void) are intentional. */
/* NOLINTBEGIN(cppcoreguidelines-macro-usage,cppcoreguidelines-macro-to-enum,modernize-macro-to-enum,cppcoreguidelines-use-enum-class,readability-identifier-naming,modernize-redundant-void-arg,modernize-use-using)
 */

#define QK_ABI_VERSION_MAJOR 1u
#define QK_ABI_VERSION_MINOR 0u

/* Name of the single symbol a plugin shared object must export. */
#define QK_PLUGIN_ENTRY_NAME "qk_plugin_entry"

#if defined(__GNUC__) || defined(__clang__)
#define QK_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define QK_PLUGIN_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Results of create() and sample(), passed as int32_t. Anything other than QK_OK is a
 * failure, and a host treats values it does not know as QK_ERROR. QK_UNSUPPORTED says the
 * source does not exist on this system (no such device); hosts treat it like QK_ERROR. */
typedef enum qk_status { QK_OK = 0, QK_ERROR = 1, QK_UNSUPPORTED = 2 } qk_status;

/* Levels of qk_host_api.log, passed as uint32_t. */
typedef enum qk_log_level {
    QK_LOG_DEBUG = 0,
    QK_LOG_INFO = 1,
    QK_LOG_WARNING = 2,
    QK_LOG_ERROR = 3,
} qk_log_level;

/* How the host formats a row's value (qk_row_desc.format). Readers must accept unknown
 * values (shown as a plain number). */
typedef enum qk_format {
    QK_FORMAT_NUMBER = 0,           /* rounded integer, no unit: "5300" */
    QK_FORMAT_PERCENT = 1,          /* value 0..1 -> "42%" */
    QK_FORMAT_CELSIUS = 2,          /* "54°C" */
    QK_FORMAT_RPM = 3,              /* "2400rpm" */
    QK_FORMAT_BYTES = 4,            /* "3.2G" */
    QK_FORMAT_BYTES_PER_SECOND = 5, /* shown like BYTES */
    QK_FORMAT_HERTZ = 6,            /* "800MHz", "3.2GHz" */
    QK_FORMAT_MILLISECONDS = 7,     /* "0.3ms", "12ms" */
    QK_FORMAT_DBM = 8,              /* "-70dBm" */
    QK_FORMAT_TEXT = 9,             /* the value is text the plugin sets (set_text) */
    QK_FORMAT_IMAGE = 10,           /* a picture (set_image_*), no header, image_* size */
} qk_format;

/* Flag words (qk_plugin_descriptor.flags, qk_row_desc.flags): bits 0..15 must be understood
 * (a host refuses the plugin or row when one it does not know is set), bits 16..31 are
 * advisory (a host ignores those it does not know). A later 1.x adds new flags to either
 * half, by whether an older host may safely ignore them. */
#define QK_FLAGS_REQUIRED 0x0000ffffu

/* qk_row_desc.flags */
#define QK_ROW_CHART 0x1u /* draw a chart under the header */

/* One row of a plugin's panel: a header "label  value" and an optional chart, or a picture
 * (QK_FORMAT_IMAGE). TEXT and IMAGE rows take no chart and no push(). Every row needs a
 * label, IMAGE rows too (shown in Preferences and the labels option, not drawn). */
typedef struct qk_row_desc
{
    uint32_t struct_size;
    uint32_t format;    /* qk_format */
    uint32_t flags;     /* QK_ROW_*; unknown required bits are refused (QK_FLAGS_REQUIRED) */
    uint32_t reserved0; /* explicit padding; must be 0 */
    double chart_max;   /* full chart height in the value's unit; 0 = automatic scale */
    const char* label;  /* UTF-8, copied by the host */
    /* Stable identifier of the row within the plugin, [a-z0-9-]+, unique: the host keys the
     * row's history (and future settings) on it, so keep it across plugin versions. */
    const char* key;
    /* QK_FORMAT_IMAGE: the picture's size in logical px, 1..256 each (the host scales what
     * the plugin sends to it, for the screen's pixel ratio too); other formats: 0. */
    uint32_t image_width;
    uint32_t image_height;
} qk_row_desc;

/* Types of qk_option.type, passed as uint32_t. */
typedef enum qk_option_type {
    QK_OPTION_BOOL = 0,   /* "true"/"false" (also 1/0, any case) */
    QK_OPTION_INT = 1,    /* a whole number within [min, max] */
    QK_OPTION_STRING = 2, /* free text, UTF-8 */
    /* Comma-separated items, each "name" or "name=label"; names and labels cannot contain
     * ',' or '='. */
    QK_OPTION_STRING_LIST = 3,
} qk_option_type;

/* One option the plugin understands, set by the user in [plugin.<name>] of qkrellm.conf
 * and on the plugin's preferences page. The host validates values against it (a bad value
 * becomes default_value, with a warning). */
typedef struct qk_option
{
    uint32_t struct_size;
    uint32_t type; /* qk_option_type */
    int64_t min;   /* QK_OPTION_INT: within the int32 range; other types: 0 */
    int64_t max;   /* QK_OPTION_INT: within the int32 range, >= min; other types: 0 */
    /* [a-zA-Z0-9]+ (ASCII), unique; not one of the host's own keys (interval, chart,
     * chartHeight, labels) and not starting with "qk" (kept for future host keys). */
    const char* key;
    const char* label;         /* for the preferences, UTF-8 */
    const char* default_value; /* as written in qkrellm.conf: "true", "5", "a, b=c" */
    const char* reserved1;     /* NULL; keeps the 32-bit size a multiple of 8 */
} qk_option;

/* qk_plugin_descriptor.flags (see QK_FLAGS_REQUIRED). */
/* sample() may block (network, slow devices): the host calls it on a thread of the plugin's
 * own, never while the previous call still runs (a round that comes due meanwhile is skipped
 * and shows no value), and publishes its values at the next tick. create() and destroy()
 * still run on the main thread. Destroying the plugin (Apply, quit) waits at most 2 s for a
 * running sample(); after that the instance is abandoned: never destroyed, never unloaded.
 * Its late sample() may then run while a new instance of the same plugin is created and
 * sampled: anything instances share (globals, statics) must be thread-safe. */
#define QK_PLUGIN_SLOW 0x1U

/* Upper bound of qk_plugin_descriptor.option_count. */
#define QK_MAX_OPTIONS 64u

/* The plugin's option values, given to create() (never NULL from the host) and read with the
 * host's config_* functions, from create()'s thread and only during create(). When an
 * accessor fails (an option this host does not know), use your own default. */
typedef struct qk_config qk_config;

/* Services the host offers to a plugin. Owned by the host; valid until destroy(). Every
 * function pointer within host->struct_size is non-NULL. A plugin never checks reserved0
 * (a later minor may use it).
 * Call these functions only from the thread that is inside create() or sample() (for a
 * QK_PLUGIN_SLOW plugin, sample() runs on a host thread other than create()'s), never from
 * threads of your own (the host ignores such calls). */
typedef struct qk_host_api
{
    uint32_t struct_size;
    uint32_t abi_major;
    uint32_t abi_minor;
    uint32_t reserved0; /* explicit padding; must be 0 */
    void* host_ctx;     /* opaque, pass back to every callback */
    /* `level`: a qk_log_level (unknown levels are logged as warnings); `message`: UTF-8,
     * copied, NULL logs an empty line. The one function that may be called from any thread
     * (including threads of the plugin's own), until destroy(). */
    void (*log)(void* host_ctx, uint32_t level, const char* message);
    /* Only inside create(): declares the next row, top to bottom. Returns its id (>= 0),
     * or -1 if the description is invalid (bad key or label, unknown flags, ...). */
    int32_t (*add_row)(void* host_ctx, const qk_row_desc* row);
    /* Only inside sample(): the row's value for this round; NaN = no value ("--"). Values
     * are kept with float precision; infinities count as no value. The first push of a row
     * in a round wins; a row not pushed gets no value for that round. */
    void (*push)(void* host_ctx, int32_t row, double value);
    /* The absolute directory the plugin was loaded from (for its data files), UTF-8;
     * valid until destroy(). */
    const char* (*plugin_dir)(void* host_ctx);
    /* Option values (only during create(), with the config it received). A key that is not
     * a declared option of that type gives QK_ERROR, NULL or -1. Strings stay valid until
     * create() returns. */
    int32_t (*config_bool)(const qk_config* config, const char* key, int32_t* out);
    int32_t (*config_int)(const qk_config* config, const char* key, int64_t* out);
    const char* (*config_string)(const qk_config* config, const char* key);
    int32_t (*config_list_count)(const qk_config* config, const char* key);
    const char* (*config_list_name)(const qk_config* config, const char* key, int32_t index);
    /* "" when the item has no label. */
    const char* (*config_list_label)(const qk_config* config, const char* key, int32_t index);
    /* Only inside sample(), like push(). Copied; kept until set again. Unlike push(), the
     * last call of a round wins, and it applies even when sample() returns QK_ERROR (the
     * same holds for set_image_*). On a TEXT row it is the value; on any other row it
     * replaces the label ("" restores the declared one). UTF-8 (invalid bytes shown as
     * U+FFFD), cut to 31 UTF-16 units; NULL counts as "". */
    void (*set_text)(void* host_ctx, int32_t row, const char* utf8);
    /* Only inside sample(), on IMAGE rows: a PNG file in memory (at most 1 MiB, 1..1024
     * pixels a side as its header says), copied;
     * shown until replaced. Send it when the picture changes, not every round (the host
     * decodes each one it gets). */
    void (*set_image_png)(void* host_ctx, int32_t row, const void* data, uint32_t size);
    /* Like set_image_png, with raw pixels: R, G, B, A bytes (straight alpha), `stride`
     * bytes per line (4 * width .. 65536), width and height 1..1024. The host reads
     * stride * (height - 1) + 4 * width bytes from `pixels`, during the call only. */
    void (*set_image_rgba)(void* host_ctx, int32_t row, uint32_t width, uint32_t height,
                           uint32_t stride, const void* pixels);
} qk_host_api;

/* What a plugin exposes. Must have static storage duration inside the plugin. */
typedef struct qk_plugin_descriptor
{
    uint32_t struct_size;
    uint32_t abi_major;      /* QK_ABI_VERSION_MAJOR the plugin was built against */
    uint32_t abi_minor;      /* QK_ABI_VERSION_MINOR the plugin was built against */
    uint32_t reserved0;      /* explicit padding; must be 0 */
    const char* id;          /* stable reverse-DNS id, e.g. "io.github.example.hello" */
    const char* name;        /* human readable, UTF-8 */
    const char* version;     /* plugin's own version string */
    const char* description; /* one line for the preferences, UTF-8; may be NULL */
    uint32_t period_ms;      /* wanted sampling period; the host rounds to whole ticks */
    uint32_t flags;          /* QK_PLUGIN_*; unknown required bits are refused */
    /* Creates an instance (a non-NULL *out_instance) and declares its rows (add_row);
     * returns a qk_status. `config` (may be ignored) is valid only during the call. On
     * failure the plugin frees what it made: destroy() is not called. */
    int32_t (*create)(const qk_host_api* host, const qk_config* config, void** out_instance);
    /* Reads the source and pushes the rows' values; returns a qk_status (QK_ERROR = no
     * values this round). */
    int32_t (*sample)(void* instance);
    /* Called exactly once for every instance create() returned with QK_OK, except a
     * QK_PLUGIN_SLOW instance abandoned in a sample() that did not return (QK_PLUGIN_SLOW). */
    void (*destroy)(void* instance);
    /* option_count pointers to options (each with its own struct_size, so qk_option can
     * grow), static in the plugin; may be NULL when option_count is 0. At most
     * QK_MAX_OPTIONS. */
    const qk_option* const* options;
    uint32_t option_count;
    uint32_t reserved1; /* explicit padding; must be 0 */
} qk_plugin_descriptor;

typedef const qk_plugin_descriptor* (*qk_plugin_entry_fn)(void);

#ifdef __cplusplus
} /* extern "C" */
#endif

/* True when the (possibly older/newer) struct pointed to by `ptr` contains `field`. */
#define QK_HAS_FIELD(ptr, type, field)                                                             \
    ((ptr)->struct_size >= offsetof(type, field) + sizeof(((type*)0)->field))

/* Defines the exported entry point returning `descriptor_ptr`. Use once per plugin. */
#ifdef __cplusplus
#define QK_DECLARE_PLUGIN_ENTRY(descriptor_ptr)                                                    \
    extern "C" QK_PLUGIN_EXPORT const qk_plugin_descriptor* qk_plugin_entry(void)                  \
    {                                                                                              \
        return (descriptor_ptr);                                                                   \
    }
#else
#define QK_DECLARE_PLUGIN_ENTRY(descriptor_ptr)                                                    \
    QK_PLUGIN_EXPORT const qk_plugin_descriptor* qk_plugin_entry(void);                            \
    QK_PLUGIN_EXPORT const qk_plugin_descriptor* qk_plugin_entry(void)                             \
    {                                                                                              \
        return (descriptor_ptr);                                                                   \
    }
#endif

/* NOLINTEND(cppcoreguidelines-macro-usage,cppcoreguidelines-macro-to-enum,modernize-macro-to-enum,cppcoreguidelines-use-enum-class,readability-identifier-naming,modernize-redundant-void-arg,modernize-use-using)
 */

#endif /* QKRELLM_PLUGIN_H */
