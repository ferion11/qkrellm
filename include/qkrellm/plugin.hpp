// SPDX-License-Identifier: GPL-3.0-or-later
// Header-only C++20 convenience layer over the C ABI in plugin.h.
// It adds no ABI of its own: everything here compiles down to plugin.h types, so a plugin
// built with this header is binary-identical in contract to one written in plain C.
#pragma once

#include "qkrellm/plugin.h"

#include <cstddef>
#include <cstdint>
#include <new>
#include <string_view>

namespace qk::plugin {

inline constexpr std::uint32_t kAbiMajor = QK_ABI_VERSION_MAJOR;
inline constexpr std::uint32_t kAbiMinor = QK_ABI_VERSION_MINOR;

/// True when `host` speaks the ABI major version this plugin was built against and offers
/// every host function of this header.
[[nodiscard]] constexpr bool isCompatible(const qk_host_api& host) noexcept
{
    return host.struct_size >= sizeof(qk_host_api) && host.abi_major == kAbiMajor;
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
               std::uint32_t periodMs = 1000) noexcept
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
        .flags = 0,
        .create = &detail::create<Impl>,
        .sample = &detail::sample<Impl>,
        .destroy = &detail::destroy<Impl>,
    };
}

} // namespace qk::plugin
