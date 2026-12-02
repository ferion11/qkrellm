// SPDX-License-Identifier: GPL-3.0-or-later
// Exercises the header-only C++ wrapper without dlopen.
#include <qkrellm/plugin.hpp>

#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>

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

// The wrapper's 1.0 host size is the 1.0 host API (exactly the header's struct at 1.0).
static_assert(qk::plugin::kHostApiSizeV1 == sizeof(qk_host_api));

// A slow plugin through the wrapper: flags reach the descriptor; sample() sets text.
class SlowPlugin
{
public:
    SlowPlugin(const qk_host_api& host, const qk_config* /*config*/)
        : m_host(&host)
    {}
    qk_status sample()
    {
        m_host->set_text(m_host->host_ctx, 0, "slow");
        return QK_OK;
    }

private:
    const qk_host_api* m_host;
};

constinit const qk_plugin_descriptor kSlow = qk::plugin::makeDescriptor<SlowPlugin>(
    "test.slow", "Slow", "1.0", "blocks", 5000, nullptr, 0, QK_PLUGIN_SLOW);

constinit const qk_plugin_descriptor kGood =
    qk::plugin::makeDescriptor<GoodPlugin>("test.good", "Good", "1.0", "good", 2000);
constinit const qk_plugin_descriptor kThrowing =
    qk::plugin::makeDescriptor<ThrowingPlugin>("test.throwing", "Throwing", "1.0", "throws");
constinit const qk_plugin_descriptor kThrowingSample =
    qk::plugin::makeDescriptor<ThrowingSample>("test.sample", "Sample", "1.0", "throws later");

std::string g_text;

void fakeSetText(void* /*ctx*/, std::int32_t row, const char* utf8)
{
    if (row == 0 && utf8 != nullptr) {
        g_text = utf8;
    }
}

// A fake config: "on" is true, "n" is 42, "s" is "text", "l" has one item "a" labelled "b".
std::int32_t fakeBool(const qk_config* /*config*/, const char* key, std::int32_t* out)
{
    if (std::string_view(key) != "on") {
        return QK_ERROR;
    }
    *out = 1;
    return QK_OK;
}
std::int32_t fakeInt(const qk_config* /*config*/, const char* key, std::int64_t* out)
{
    if (std::string_view(key) != "n") {
        return QK_ERROR;
    }
    *out = 42;
    return QK_OK;
}
const char* fakeString(const qk_config* /*config*/, const char* key)
{
    return std::string_view(key) == "s" ? "text" : nullptr;
}
std::int32_t fakeCount(const qk_config* /*config*/, const char* key)
{
    return std::string_view(key) == "l" ? 1 : -1;
}
const char* fakeItem(const qk_config* /*config*/, const char* key, std::int32_t index)
{
    return std::string_view(key) == "l" && index == 0 ? "a" : nullptr;
}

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
        .config_bool = &fakeBool,
        .config_int = &fakeInt,
        .config_string = &fakeString,
        .config_list_count = &fakeCount,
        .config_list_name = &fakeItem,
        .config_list_label = &fakeItem,
        .set_text = &fakeSetText,
        .set_image_png = nullptr,
        .set_image_rgba = nullptr,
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

    if (kSlow.flags != QK_PLUGIN_SLOW || kGood.flags != 0) {
        return fail("makeDescriptor flags");
    }
    if (kSlow.create(&host, nullptr, &instance) != QK_OK || kSlow.sample(instance) != QK_OK ||
        g_text != "slow") {
        return fail("slow plugin set_text");
    }
    kSlow.destroy(instance);

    qk_host_api wrongMajor = host;
    wrongMajor.abi_major = QK_ABI_VERSION_MAJOR + 1;
    if (kGood.create(&wrongMajor, nullptr, &instance) != QK_ERROR) {
        return fail("incompatible host accepted");
    }

    // Config wraps the accessors (a non-null config pointer stands for the host's).
    const qk::plugin::Config config(host, reinterpret_cast<const qk_config*>(&host)); // NOLINT
    if (config.boolean("on") != true || config.boolean("off").has_value() ||
        config.integer("n") != 42 || std::string_view(config.string("s")) != "text" ||
        config.listCount("l") != 1 || std::string_view(config.listName("l", 0)) != "a" ||
        config.listCount("x") != -1 || qk::plugin::Config(host, nullptr).integer("n")) {
        return fail("Config accessors");
    }

    std::puts("abi_cpp: OK");
    return 0;
}
