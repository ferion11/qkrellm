// SPDX-License-Identifier: GPL-3.0-or-later
// Exercises the header-only C++ wrapper without dlopen.
#include <qkrellm/plugin.hpp>

#include <cstdint>
#include <cstdio>
#include <stdexcept>

namespace {

int g_logCalls = 0; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): test probe

void testLog(void* /*ctx*/, std::uint32_t /*level*/, const char* /*message*/)
{
    ++g_logCalls;
}

class GoodPlugin
{
public:
    GoodPlugin(const qk_host_api& host, const qk_config* /*config*/)
    {
        qk::plugin::Logger(host).info("good: created");
    }
    static qk_status sample() { return QK_OK; }
};

class ThrowingPlugin
{
public:
    ThrowingPlugin(const qk_host_api& /*host*/, const qk_config* /*config*/)
    {
        throw std::runtime_error("boom");
    }
    static qk_status sample() { return QK_OK; }
};

class ThrowingSample
{
public:
    ThrowingSample(const qk_host_api& /*host*/, const qk_config* /*config*/) {}
    [[noreturn]] static qk_status sample() { throw std::runtime_error("boom"); }
};

constinit const qk_plugin_descriptor kGood =
    qk::plugin::makeDescriptor<GoodPlugin>("test.good", "Good", "1.0", "good", 2000);
constinit const qk_plugin_descriptor kThrowing =
    qk::plugin::makeDescriptor<ThrowingPlugin>("test.throwing", "Throwing", "1.0", "throws");
constinit const qk_plugin_descriptor kThrowingSample =
    qk::plugin::makeDescriptor<ThrowingSample>("test.sample", "Sample", "1.0", "throws later");

int fail(const char* what)
{
    std::fprintf(stderr, "abi_cpp: FAIL: %s\n", what);
    return 1;
}

} // namespace

int main()
{
    const qk_host_api host{
        .struct_size = sizeof(qk_host_api),
        .abi_major = QK_ABI_VERSION_MAJOR,
        .abi_minor = QK_ABI_VERSION_MINOR,
        .reserved0 = 0,
        .host_ctx = nullptr,
        .log = &testLog,
        .add_row = nullptr,
        .push = nullptr,
        .plugin_dir = nullptr,
    };

    void* instance = nullptr;
    if (kGood.create(&host, nullptr, &instance) != QK_OK || instance == nullptr) {
        return fail("good create");
    }
    if (kGood.sample(instance) != QK_OK || kGood.period_ms != 2000) {
        return fail("good sample/period");
    }
    kGood.destroy(instance);
    if (g_logCalls != 1) {
        return fail("logger");
    }
    // An exception inside sample() must become QK_ERROR too.
    if (kThrowingSample.create(&host, nullptr, &instance) != QK_OK ||
        kThrowingSample.sample(instance) != QK_ERROR) {
        return fail("sample exception leaked or status wrong");
    }
    kThrowingSample.destroy(instance);

    // An exception inside the plugin constructor must become QK_ERROR, not cross the ABI.
    instance = &g_logCalls; // any non-null sentinel
    if (kThrowing.create(&host, nullptr, &instance) != QK_ERROR || instance != nullptr) {
        return fail("exception leaked or status wrong");
    }

    qk_host_api wrongMajor = host;
    wrongMajor.abi_major = QK_ABI_VERSION_MAJOR + 1;
    if (kGood.create(&wrongMajor, nullptr, &instance) != QK_ERROR) {
        return fail("incompatible host accepted");
    }

    std::puts("abi_cpp: OK");
    return 0;
}
