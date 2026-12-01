/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * qkrellm plugin ABI — public C interface.
 *
 * STATUS: v0.2 DRAFT. Unstable until milestone M4 freezes ABI v1 (breaking changes are
 * allowed until then and noted in CHANGELOG.md).
 *
 * Rules (enforced by tests/abi and include/qkrellm/AGENTS.md):
 *  - Pure C11, no Qt, no C++ types. Plugins never link Qt; the host does all drawing.
 *  - Every struct starts with `uint32_t struct_size` and is append-only: never reorder,
 *    remove or change the type of an existing field. Readers must check QK_HAS_FIELD
 *    before touching a field added in a later minor version.
 *  - Adding a field/function  -> bump QK_ABI_VERSION_MINOR.
 *  - Any incompatible change  -> bump QK_ABI_VERSION_MAJOR (the host refuses other majors).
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

#define QK_ABI_VERSION_MAJOR 0u
#define QK_ABI_VERSION_MINOR 2u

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

/* Results of create() and sample(), passed as int32_t. */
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
} qk_format;

/* qk_row_desc.flags */
#define QK_ROW_CHART 0x1u /* draw a chart under the header */

/* One row of a plugin's panel: a header "label  value" and an optional chart. */
typedef struct qk_row_desc
{
    uint32_t struct_size;
    uint32_t format;    /* qk_format */
    uint32_t flags;     /* QK_ROW_*; unknown bits are refused */
    uint32_t reserved0; /* explicit padding; must be 0 */
    double chart_max;   /* full chart height in the value's unit; 0 = automatic scale */
    const char* label;  /* UTF-8, copied by the host */
    /* Stable identifier of the row within the plugin, [a-z0-9-]+, unique: the host keys the
     * row's history (and future settings) on it, so keep it across plugin versions. */
    const char* key;
} qk_row_desc;

/* The plugin's options as stored by the host. Opaque; accessors arrive in a later 0.x. */
typedef struct qk_config qk_config;

/* Services the host offers to a plugin. Owned by the host; valid until destroy().
 * Call these functions only from the thread that is inside create() or sample(), never
 * from threads of your own (the host ignores such calls). */
typedef struct qk_host_api
{
    uint32_t struct_size;
    uint32_t abi_major;
    uint32_t abi_minor;
    uint32_t reserved0; /* explicit padding; must be 0 */
    void* host_ctx;     /* opaque, pass back to every callback */
    /* `level`: a qk_log_level. */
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
    uint32_t flags;          /* none defined yet; must be 0 */
    /* Creates an instance (a non-NULL *out_instance) and declares its rows (add_row);
     * returns a qk_status. `config` (may be ignored) is valid only during the call. On
     * failure the plugin frees what it made: destroy() is not called. */
    int32_t (*create)(const qk_host_api* host, const qk_config* config, void** out_instance);
    /* Reads the source and pushes the rows' values; returns a qk_status (QK_ERROR = no
     * values this round). */
    int32_t (*sample)(void* instance);
    /* Called exactly once for every instance create() returned with QK_OK. */
    void (*destroy)(void* instance);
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
