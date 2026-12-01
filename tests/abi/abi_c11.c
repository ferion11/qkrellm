/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Loads a plugin exactly as the host will (dlopen + dlsym) using only the public C header. */
#include <qkrellm/plugin.h>

#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

/* Layout is part of the ABI. If one of these fires, you changed the ABI: read
 * include/qkrellm/AGENTS.md before "fixing" the assertion. */
_Static_assert(offsetof(qk_host_api, struct_size) == 0, "struct_size must be first");
_Static_assert(offsetof(qk_plugin_descriptor, struct_size) == 0, "struct_size must be first");
_Static_assert(offsetof(qk_row_desc, struct_size) == 0, "struct_size must be first");
_Static_assert(offsetof(qk_row_desc, format) == 4, "qk_row_desc v0.2 layout changed");
_Static_assert(offsetof(qk_row_desc, flags) == 8, "qk_row_desc v0.2 layout changed");
_Static_assert(offsetof(qk_row_desc, chart_max) == 16, "qk_row_desc v0.2 layout changed");
_Static_assert(offsetof(qk_row_desc, label) == 24, "qk_row_desc v0.2 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, id) == 16,
               "qk_plugin_descriptor v0.2 layout changed");
_Static_assert(offsetof(qk_host_api, host_ctx) == 16, "qk_host_api v0.2 layout changed");
#if UINTPTR_MAX == 0xFFFFFFFFFFFFFFFFu
_Static_assert(sizeof(qk_row_desc) == 40, "qk_row_desc v0.2 layout changed");
_Static_assert(offsetof(qk_row_desc, key) == 32, "qk_row_desc v0.2 layout changed");
_Static_assert(sizeof(qk_host_api) == 56, "qk_host_api v0.2 layout changed");
_Static_assert(offsetof(qk_host_api, log) == 24, "qk_host_api v0.2 layout changed");
_Static_assert(offsetof(qk_host_api, add_row) == 32, "qk_host_api v0.2 layout changed");
_Static_assert(offsetof(qk_host_api, push) == 40, "qk_host_api v0.2 layout changed");
_Static_assert(offsetof(qk_host_api, plugin_dir) == 48, "qk_host_api v0.2 layout changed");
_Static_assert(sizeof(qk_plugin_descriptor) == 80, "qk_plugin_descriptor v0.2 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, name) == 24,
               "qk_plugin_descriptor v0.2 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, version) == 32,
               "qk_plugin_descriptor v0.2 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, description) == 40,
               "qk_plugin_descriptor v0.2 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, period_ms) == 48,
               "qk_plugin_descriptor v0.2 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, flags) == 52,
               "qk_plugin_descriptor v0.2 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, create) == 56,
               "qk_plugin_descriptor v0.2 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, sample) == 64,
               "qk_plugin_descriptor v0.2 layout changed");
_Static_assert(offsetof(qk_plugin_descriptor, destroy) == 72,
               "qk_plugin_descriptor v0.2 layout changed");
#elif UINTPTR_MAX == 0xFFFFFFFFu
_Static_assert(sizeof(qk_row_desc) == 32, "qk_row_desc v0.2 layout changed (32-bit)");
_Static_assert(offsetof(qk_row_desc, key) == 28, "qk_row_desc v0.2 layout changed (32-bit)");
_Static_assert(sizeof(qk_host_api) == 36, "qk_host_api v0.2 layout changed (32-bit)");
_Static_assert(offsetof(qk_host_api, plugin_dir) == 32, "qk_host_api v0.2 layout changed (32-bit)");
_Static_assert(sizeof(qk_plugin_descriptor) == 52,
               "qk_plugin_descriptor v0.2 layout changed (32-bit)");
_Static_assert(offsetof(qk_plugin_descriptor, period_ms) == 32,
               "qk_plugin_descriptor v0.2 layout changed (32-bit)");
_Static_assert(offsetof(qk_plugin_descriptor, destroy) == 48,
               "qk_plugin_descriptor v0.2 layout changed (32-bit)");
#endif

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
    desc->destroy(instance);
    if (g_log_calls != 1) {
        return fail("plugin did not log through the host API");
    }
    if (g_push_calls != 2 || g_pushed[0] != 1.0 || g_pushed[1] != 2.0) {
        return fail("expected pushes 1 then 2 on row 0");
    }

    /* Descriptor strings live inside the plugin: use them before dlclose(). */
    printf("abi_c11: OK (%s %s)\n", desc->id, desc->version);
    dlclose(handle);
    return 0;
}
