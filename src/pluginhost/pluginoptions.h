// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/config.h"

#include <qkrellm/plugin.h>

#include <cstdint>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace qk::pluginhost {
class PluginOptions;
} // namespace qk::pluginhost

/// What the plugin receives as `const qk_config*` (opaque on the C side).
struct qk_config
{
    const qk::pluginhost::PluginOptions* options;
};

namespace qk::pluginhost {

/// The validated option values of one plugin instance: the plugin's declared options
/// (descriptor->options; invalid declarations are dropped with a warning) read from its
/// [plugin.<name>] settings (a missing value is the default; an invalid one is the default
/// with a warning), plus the host's own keys every plugin has: interval, chart, chartHeight
/// and labels. Also the qk_config a plugin reads in create(), through install()'s functions,
/// while active.
class PluginOptions
{
public:
    static constexpr int kMaxIntervalSeconds = 3600;
    static constexpr int kMaxChartHeight = 200;

    /// `report` false: no warnings (the preferences' discovery; loading reports them).
    PluginOptions(std::string plugin, const qk_plugin_descriptor& descriptor,
                  const core::PluginSettings& settings, bool report = true);
    PluginOptions(const PluginOptions&) = delete;
    PluginOptions& operator=(const PluginOptions&) = delete;
    PluginOptions(PluginOptions&&) = delete;
    PluginOptions& operator=(PluginOptions&&) = delete;
    ~PluginOptions() = default;

    /// The config handed to create(); the accessors answer only while active.
    [[nodiscard]] const qk_config* config() const { return &m_view; }
    /// Accessors answer while active, and only on the thread that activated.
    void setActive(bool active)
    {
        m_active = active;
        m_thread = std::this_thread::get_id();
    }

    /// Points the host API's config_* functions at this class's accessors.
    static void install(qk_host_api& host);

    [[nodiscard]] std::optional<int> intervalSeconds() const { return m_interval; }
    [[nodiscard]] bool chart() const { return m_chart; }
    [[nodiscard]] int chartHeight() const { return m_chartHeight; } ///< 0 = the theme's
    /// The `labels` entry for a row key, else `fallback`.
    [[nodiscard]] std::string labelFor(const std::string& rowKey,
                                       const std::string& fallback) const;
    /// Reports `labels` entries naming no row (once, after create()).
    void checkLabels(const std::vector<std::string>& rowKeys) const;

    struct Item
    {
        std::string name;
        std::string label; ///< "" = none
    };
    struct Value
    {
        std::string key;
        std::string label;
        std::uint32_t type = QK_OPTION_STRING;
        std::int64_t min = 0;
        std::int64_t max = 0;
        std::string defaultValue;
        bool boolean = false;
        std::int64_t integer = 0;
        std::string text;
        std::vector<Item> items;
    };
    /// The declared options that survived validation, with their values.
    [[nodiscard]] const std::vector<Value>& values() const { return m_values; }

    /// Parses `text` as an item list ("a, b=label"): empty items skipped.
    [[nodiscard]] static std::vector<Item> parseList(const std::string& text);
    /// "true"/"false"/"1"/"0", any case and spaces.
    [[nodiscard]] static std::optional<bool> parseBool(const std::string& text);

private:
    [[nodiscard]] const Value* find(const char* key, std::uint32_t type) const;
    void warn(const std::string& message) const;

    static std::int32_t configBool(const qk_config* config, const char* key,
                                   std::int32_t* out) noexcept;
    static std::int32_t configInt(const qk_config* config, const char* key,
                                  std::int64_t* out) noexcept;
    static const char* configString(const qk_config* config, const char* key) noexcept;
    static std::int32_t configListCount(const qk_config* config, const char* key) noexcept;
    static const char* configListName(const qk_config* config, const char* key,
                                      std::int32_t index) noexcept;
    static const char* configListLabel(const qk_config* config, const char* key,
                                       std::int32_t index) noexcept;

    std::string m_plugin;
    bool m_report = true;
    qk_config m_view{};
    bool m_active = false;
    std::thread::id m_thread;
    std::vector<Value> m_values;
    std::optional<int> m_interval;
    bool m_chart = true;
    int m_chartHeight = 0;
    std::vector<Item> m_labels;
};

} // namespace qk::pluginhost
