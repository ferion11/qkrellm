/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Loads a plugin exactly as the host will (dlopen + dlsym) using only the public C header. */
#include <qkrellm/plugin.h>

#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

/* Layout and values are part of the ABI, pinned for 1.0 in abi_layout.h. */
#include "abi_layout.h"

static int g_log_calls = 0;
static int g_rows = 0;
static double g_pushed[4];
static int g_push_calls = 0;

static void test_log(void* ctx, uint32_t level, const char* message)
{
    (void)ctx;
    (void)level;
    (void)message;
    ++g_log_calls;
}

static int32_t test_add_row(void* ctx, const qk_row_desc* row)
{
    (void)ctx;
    if (row == NULL || row->struct_size < sizeof(qk_row_desc) || row->label == NULL) {
        return -1;
    }
    return g_rows++;
}

static void test_push(void* ctx, int32_t row, double value)
{
    (void)ctx;
    if (row == 0 && g_push_calls < 4) {
        g_pushed[g_push_calls] = value;
    }
    ++g_push_calls;
}

/* A fake config: every int option is 5 ("step"), nothing else exists. */
/* The signature is the ABI's: `out` stays non-const. */
static int32_t test_config_bool(const qk_config* config, const char* key,
                                int32_t* out) /* NOLINT(readability-non-const-parameter) */
{
    (void)config;
    (void)key;
    (void)out;
    return QK_ERROR;
}

static char g_label[32];

static void test_set_text(void* ctx, int32_t row, const char* utf8)
{
    (void)ctx;
    if (row == 0 && utf8 != NULL) {
        snprintf(g_label, sizeof g_label, "%s", utf8);
    }
}

static int32_t test_config_int(const qk_config* config, const char* key, int64_t* out)
{
    (void)config;
    if (key == NULL || strcmp(key, "step") != 0) {
        return QK_ERROR;
    }
    *out = 5;
    return QK_OK;
}

static const char* test_config_string(const qk_config* config, const char* key)
{
    (void)config;
    (void)key;
    return NULL;
}

static int32_t test_config_list_count(const qk_config* config, const char* key)
{
    (void)config;
    (void)key;
    return -1;
}

static const char* test_config_list_item(const qk_config* config, const char* key, int32_t index)
{
    (void)config;
    (void)key;
    (void)index;
    return NULL;
}

static const char* test_plugin_dir(void* ctx)
{
    (void)ctx;
    return "/nonexistent";
}

static int fail(const char* what)
{
    fprintf(stderr, "abi_c11: FAIL: %s\n", what);
    return 1;
}

int main(int argc, char** argv)
{
    if (strcmp(QK_PLUGIN_ENTRY_NAME, "qk_plugin_entry") != 0) {
        return fail("QK_PLUGIN_ENTRY_NAME changed");
    }
    if (argc != 2) {
        return fail("usage: abi_c11 <plugin.so>");
    }
    void* handle = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (handle == NULL) {
        fprintf(stderr, "dlopen: %s\n", dlerror());
        return fail("dlopen");
    }

    /* ISO C forbids casting void* to a function pointer; copy the bits instead (POSIX-blessed). */
    void* symbol = dlsym(handle, QK_PLUGIN_ENTRY_NAME);
    if (symbol == NULL) {
        return fail("entry symbol not exported");
    }
    qk_plugin_entry_fn entry = NULL;
    memcpy((void*)&entry, (const void*)&symbol, sizeof entry);

    const qk_plugin_descriptor* desc = entry();
    if (desc == NULL) {
        return fail("entry returned NULL");
    }
    if (desc->abi_major != QK_ABI_VERSION_MAJOR) {
        return fail("ABI major mismatch");
    }
    if (!QK_HAS_FIELD(desc, qk_plugin_descriptor, destroy)) {
        return fail("descriptor too small");
    }
    if (desc->option_count != 1 || desc->options == NULL || desc->options[0] == NULL ||
        desc->options[0]->type != QK_OPTION_INT) {
        return fail("expected one INT option");
    }
    if (desc->id == NULL || desc->create == NULL || desc->sample == NULL || desc->destroy == NULL ||
        desc->description == NULL || desc->flags != 0) {
        return fail("descriptor incomplete");
    }

    const qk_host_api host = {
        .struct_size = sizeof(qk_host_api),
        .abi_major = QK_ABI_VERSION_MAJOR,
        .abi_minor = QK_ABI_VERSION_MINOR,
        .reserved0 = 0,
        .host_ctx = NULL,
        .log = test_log,
        .add_row = test_add_row,
        .push = test_push,
        .plugin_dir = test_plugin_dir,
        .config_bool = test_config_bool,
        .config_int = test_config_int,
        .config_string = test_config_string,
        .config_list_count = test_config_list_count,
        .config_list_name = test_config_list_item,
        .config_list_label = test_config_list_item,
        .set_text = test_set_text,
        .set_image_png = NULL,
        .set_image_rgba = NULL,
    };
    void* instance = NULL;
    if (desc->create(&host, NULL, &instance) != QK_OK || instance == NULL) {
        return fail("create");
    }
    if (g_rows != 1) {
        return fail("expected exactly one row");
    }
    for (int round = 0; round < 2; ++round) {
        if (desc->sample(instance) != QK_OK) {
            return fail("sample");
        }
    }
    if (strcmp(g_label, "Hello +5") != 0) {
        return fail("set_text: the example labels its row with its step");
    }
    desc->destroy(instance);
    if (g_log_calls != 1) {
        return fail("plugin did not log through the host API");
    }
    if (g_push_calls != 2 || g_pushed[0] != 5.0 || g_pushed[1] != 10.0) {
        return fail("expected pushes 5 then 10 on row 0 (option step = 5)");
    }

    /* Descriptor strings live inside the plugin: use them before dlclose(). */
    printf("abi_c11: OK (%s %s)\n", desc->id, desc->version);
    dlclose(handle);
    return 0;
}
