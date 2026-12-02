// SPDX-License-Identifier: GPL-3.0-or-later WITH AdditionRef-qkrellm-plugin-exception
// Header-only C++20 convenience layer over the C ABI in plugin.h.
// It adds no ABI of its own: everything here compiles down to plugin.h types, so a plugin
// built with this header is binary-identical in contract to one written in plain C.
#pragma once

#include "qkrellm/plugin.h"

#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>
#include <string_view>

namespace qk::plugin {

inline constexpr std::uint32_t kAbiMajor = QK_ABI_VERSION_MAJOR;
inline constexpr std::uint32_t kAbiMinor = QK_ABI_VERSION_MINOR;

/// Size of the 1.0 host API: every 1.x host offers at least these functions.
inline constexpr std::size_t kHostApiSizeV1 =
    offsetof(qk_host_api, set_image_rgba) + sizeof(qk_host_api::set_image_rgba);

/// True when `host` speaks the ABI major version this plugin was built against (any 1.x
/// host). Host functions added after 1.0 must be checked with QK_HAS_FIELD before use.
[[nodiscard]] constexpr bool isCompatible(const qk_host_api& host) noexcept
{
    return host.struct_size >= kHostApiSizeV1 && host.abi_major == kAbiMajor;
}

/// Thin RAII-free logger bound to the host callbacks.
class Logger
{
public:
    explicit constexpr Logger(const qk_host_api& host) noexcept
        : m_host(&host)
    {}

    void log(qk_log_level level, const char* message) const noexcept
    {
        if (m_host->log != nullptr) {
            m_host->log(m_host->host_ctx, static_cast<std::uint32_t>(level), message);
        }
    }
    void info(const char* message) const noexcept { log(QK_LOG_INFO, message); }
    void warning(const char* message) const noexcept { log(QK_LOG_WARNING, message); }

private:
    const qk_host_api* m_host;
};

/// The option values given to the constructor (valid only while it runs).
class Config
{
public:
    constexpr Config(const qk_host_api& host, const qk_config* config) noexcept
        : m_host(&host)
        , m_config(config)
    {}

    [[nodiscard]] std::optional<bool> boolean(const char* key) const noexcept
    {
        std::int32_t value = 0;
        if (m_config == nullptr || m_host->config_bool(m_config, key, &value) != QK_OK) {
            return std::nullopt;
        }
        return value != 0;
    }
    [[nodiscard]] std::optional<std::int64_t> integer(const char* key) const noexcept
    {
        std::int64_t value = 0;
        if (m_config == nullptr || m_host->config_int(m_config, key, &value) != QK_OK) {
            return std::nullopt;
        }
        return value;
    }
    /// nullptr when `key` is not a string option.
    [[nodiscard]] const char* string(const char* key) const noexcept
    {
        return m_config == nullptr ? nullptr : m_host->config_string(m_config, key);
    }
    /// -1 when `key` is not a list option.
    [[nodiscard]] int listCount(const char* key) const noexcept
    {
        return m_config == nullptr ? -1 : m_host->config_list_count(m_config, key);
    }
    [[nodiscard]] const char* listName(const char* key, int index) const noexcept
    {
        return m_config == nullptr ? nullptr : m_host->config_list_name(m_config, key, index);
    }
    [[nodiscard]] const char* listLabel(const char* key, int index) const noexcept
    {
        return m_config == nullptr ? nullptr : m_host->config_list_label(m_config, key, index);
    }

private:
    const qk_host_api* m_host;
    const qk_config* m_config;
};

namespace detail {

// Exceptions must never cross the C boundary: catch everything here.
template<typename Impl>
std::int32_t create(const qk_host_api* host, const qk_config* config, void** outInstance) noexcept
{
    if (host == nullptr || outInstance == nullptr || !isCompatible(*host)) {
        return QK_ERROR;
    }
    try {
        *outInstance = new Impl(*host, config);
        return QK_OK;
    } catch (...) {
        *outInstance = nullptr;
        return QK_ERROR;
    }
}

template<typename Impl>
std::int32_t sample(void* instance) noexcept
{
    try {
        return static_cast<std::int32_t>(static_cast<Impl*>(instance)->sample());
    } catch (...) {
        return QK_ERROR;
    }
}

template<typename Impl>
void destroy(void* instance) noexcept
{
    delete static_cast<Impl*>(instance);
}

} // namespace detail

/// Builds a descriptor for a C++ class `Impl` with a constructor
/// `Impl(const qk_host_api&, const qk_config*)` (declare rows there with host.add_row) and a
/// method `qk_status sample()` (push values with host.push). Exceptions from either become
/// QK_ERROR. Store the result in a namespace-scope `constinit` variable and pass its address
/// to QK_DECLARE_PLUGIN_ENTRY.
template<typename Impl>
[[nodiscard]] constexpr qk_plugin_descriptor
makeDescriptor(const char* id, const char* name, const char* version, const char* description,
               std::uint32_t periodMs = 1000, const qk_option* const* options = nullptr,
               std::uint32_t optionCount = 0, std::uint32_t flags = 0) noexcept
{
    return qk_plugin_descriptor{
        .struct_size = sizeof(qk_plugin_descriptor),
        .abi_major = kAbiMajor,
        .abi_minor = kAbiMinor,
        .reserved0 = 0,
        .id = id,
        .name = name,
        .version = version,
        .description = description,
        .period_ms = periodMs,
        .flags = flags, // e.g. QK_PLUGIN_SLOW
        .create = &detail::create<Impl>,
        .sample = &detail::sample<Impl>,
        .destroy = &detail::destroy<Impl>,
        .options = options,
        .option_count = optionCount,
        .reserved1 = 0,
    };
}

} // namespace qk::plugin
