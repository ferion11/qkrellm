/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The ABI 1.0 layout and values, frozen (ADR 0017): every field's offset and every struct's
 * size on 64-bit (LP64) and 32-bit (ILP32) targets, and every value of the 1.0 enums and
 * macros. Included by abi_c11.c and compiled on its own for a 32-bit target
 * (abi.layout_32bit). A failing assert here means an incompatible change: read
 * include/qkrellm/AGENTS.md. Fields appended in later minors get pins of their own; these
 * stay as they are. */
#ifndef QKRELLM_ABI_LAYOUT_H
#define QKRELLM_ABI_LAYOUT_H

#include <qkrellm/plugin.h>

#include <stddef.h>
#include <stdint.h>

/* NOLINTBEGIN(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers) */

_Static_assert(QK_ABI_VERSION_MAJOR == 1U && QK_ABI_VERSION_MINOR == 0U, "this file pins ABI v1.0");
_Static_assert(QK_OK == 0 && QK_ERROR == 1 && QK_UNSUPPORTED == 2, "qk_status values changed");
_Static_assert(QK_LOG_DEBUG == 0 && QK_LOG_INFO == 1 && QK_LOG_WARNING == 2 && QK_LOG_ERROR == 3,
               "qk_log_level values changed");
_Static_assert(QK_FORMAT_NUMBER == 0 && QK_FORMAT_PERCENT == 1 && QK_FORMAT_CELSIUS == 2 &&
                   QK_FORMAT_RPM == 3 && QK_FORMAT_BYTES == 4 && QK_FORMAT_BYTES_PER_SECOND == 5 &&
                   QK_FORMAT_HERTZ == 6 && QK_FORMAT_MILLISECONDS == 7 && QK_FORMAT_DBM == 8 &&
                   QK_FORMAT_TEXT == 9 && QK_FORMAT_IMAGE == 10,
               "qk_format values changed");
_Static_assert(QK_OPTION_BOOL == 0 && QK_OPTION_INT == 1 && QK_OPTION_STRING == 2 &&
                   QK_OPTION_STRING_LIST == 3,
               "qk_option_type values changed");
_Static_assert(QK_FLAGS_REQUIRED == 0x0000ffffU, "QK_FLAGS_REQUIRED changed");
_Static_assert(QK_PLUGIN_SLOW == 0x1U, "QK_PLUGIN_SLOW changed");
_Static_assert(QK_ROW_CHART == 0x1U, "QK_ROW_CHART changed");
_Static_assert(QK_MAX_OPTIONS == 64U, "QK_MAX_OPTIONS changed");
/* QK_PLUGIN_ENTRY_NAME is checked at run time by abi_c11.c (the symbol it looks up). */

#if UINTPTR_MAX == 0xFFFFFFFFFFFFFFFFu
_Static_assert(sizeof(qk_row_desc) == 48, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, struct_size) == 0, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, format) == 4, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, flags) == 8, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, reserved0) == 12, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, chart_max) == 16, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, label) == 24, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, key) == 32, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, image_width) == 40, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, image_height) == 44, "qk_row_desc 1.0 layout changed");
_Static_assert(sizeof(qk_option) == 56, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, struct_size) == 0, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, type) == 4, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, min) == 8, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, max) == 16, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, key) == 24, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, label) == 32, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, default_value) == 40, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, reserved1) == 48, "qk_option 1.0 layout changed");
_Static_assert(sizeof(qk_host_api) == 128, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, struct_size) == 0, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, abi_major) == 4, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, abi_minor) == 8, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, reserved0) == 12, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, host_ctx) == 16, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, log) == 24, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, add_row) == 32, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, push) == 40, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, plugin_dir) == 48, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_bool) == 56, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_int) == 64, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_string) == 72, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_list_count) == 80, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_list_name) == 88, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_list_label) == 96, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, set_text) == 104, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, set_image_png) == 112, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, set_image_rgba) == 120, "qk_host_api 1.0 layout changed");
_Static_assert(sizeof(qk_plugin_descriptor) == 96, "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, struct_size) == 0,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, abi_major) == 4,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, abi_minor) == 8,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, reserved0) == 12,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, id) == 16, "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, name) == 24,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, version) == 32,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, description) == 40,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, period_ms) == 48,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, flags) == 52,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, create) == 56,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, sample) == 64,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, destroy) == 72,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, options) == 80,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, option_count) == 88,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, reserved1) == 92,
               "qk_plugin_descriptor 1.0 layout changed");
#elif UINTPTR_MAX == 0xFFFFFFFFu
_Static_assert(sizeof(qk_row_desc) == 40, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, struct_size) == 0, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, format) == 4, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, flags) == 8, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, reserved0) == 12, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, chart_max) == 16, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, label) == 24, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, key) == 28, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, image_width) == 32, "qk_row_desc 1.0 layout changed");
_Static_assert(offsetof(qk_row_desc, image_height) == 36, "qk_row_desc 1.0 layout changed");
_Static_assert(sizeof(qk_option) == 40, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, struct_size) == 0, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, type) == 4, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, min) == 8, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, max) == 16, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, key) == 24, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, label) == 28, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, default_value) == 32, "qk_option 1.0 layout changed");
_Static_assert(offsetof(qk_option, reserved1) == 36, "qk_option 1.0 layout changed");
_Static_assert(sizeof(qk_host_api) == 72, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, struct_size) == 0, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, abi_major) == 4, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, abi_minor) == 8, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, reserved0) == 12, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, host_ctx) == 16, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, log) == 20, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, add_row) == 24, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, push) == 28, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, plugin_dir) == 32, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_bool) == 36, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_int) == 40, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_string) == 44, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_list_count) == 48, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_list_name) == 52, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, config_list_label) == 56, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, set_text) == 60, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, set_image_png) == 64, "qk_host_api 1.0 layout changed");
_Static_assert(offsetof(qk_host_api, set_image_rgba) == 68, "qk_host_api 1.0 layout changed");
_Static_assert(sizeof(qk_plugin_descriptor) == 64, "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, struct_size) == 0,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, abi_major) == 4,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, abi_minor) == 8,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, reserved0) == 12,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, id) == 16, "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, name) == 20,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, version) == 24,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, description) == 28,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, period_ms) == 32,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, flags) == 36,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, create) == 40,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, sample) == 44,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, destroy) == 48,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, options) == 52,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, option_count) == 56,
               "qk_plugin_descriptor 1.0 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, reserved1) == 60,
               "qk_plugin_descriptor 1.0 layout changed");
#else
#error "unknown pointer size"
#endif

/* NOLINTEND(readability-magic-numbers,cppcoreguidelines-avoid-magic-numbers) */

#endif /* QKRELLM_ABI_LAYOUT_H */
