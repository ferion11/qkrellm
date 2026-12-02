// SPDX-License-Identifier: GPL-3.0-or-later
#include "pluginhost/pluginoptions.h"

#include "pluginhost/abisizes.h"

#include <QtGlobal>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <limits>
#include <string_view>
#include <thread>
#include <utility>

namespace qk::pluginhost {

namespace {

constexpr std::array<std::string_view, 4> kReserved{
    "interval",
    "chart",
    "chartHeight",
    "labels",
};

std::string_view trim(std::string_view s)
{
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string_view::npos) {
        return {};
    }
    return s.substr(first, s.find_last_not_of(" \t") - first + 1);
}

/// [a-zA-Z0-9]+ in ASCII (not the locale's idea of alphanumeric).
bool isOptionKey(const char* key)
{
    return key != nullptr && !std::string_view(key).empty() &&
           std::ranges::all_of(std::string_view(key), [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
           });
}

constexpr std::int64_t kInt32Min = std::numeric_limits<std::int32_t>::min();
constexpr std::int64_t kInt32Max = std::numeric_limits<std::int32_t>::max();

std::optional<std::int64_t> parseInt(const std::string& text)
{
    return core::parseSettingInt(text);
}

} // namespace

std::optional<bool> PluginOptions::parseBool(const std::string& text)
{
    return core::parseSettingBool(text);
}

std::vector<PluginOptions::Item> PluginOptions::parseList(const std::string& text)
{
    std::vector<Item> items;
    std::string_view rest(text);
    while (!rest.empty()) {
        const auto comma = rest.find(',');
        const std::string_view item = trim(rest.substr(0, comma));
        rest = comma == std::string_view::npos ? std::string_view() : rest.substr(comma + 1);
        if (item.empty()) {
            continue;
        }
        const auto eq = item.find('=');
        const std::string_view name = trim(item.substr(0, eq));
        if (name.empty()) {
            continue;
        }
        items.push_back({
            .name = std::string(name),
            .label = eq == std::string_view::npos ? std::string()
                                                  : std::string(trim(item.substr(eq + 1))),
        });
    }
    return items;
}

PluginOptions::PluginOptions(std::string plugin, const qk_plugin_descriptor& descriptor,
                             const core::PluginSettings& settings, bool report)
    : m_plugin(std::move(plugin))
    , m_report(report)
    , m_view{.options = this}
{
    const auto setting = [&](const std::string& key) -> const std::string* {
        const auto it = settings.find(key);
        return it == settings.end() ? nullptr : &it->second;
    };

    // The plugin's declared options.
    const qk_option* const* options = descriptor.options;
    const std::uint32_t count = std::min(descriptor.option_count, std::uint32_t{QK_MAX_OPTIONS});
    for (std::uint32_t i = 0; options != nullptr && i < count; ++i) {
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): a C array
        const qk_option* option = options[i];
        if (option == nullptr) {
            warn("option " + std::to_string(i) + " ignored: NULL");
            continue;
        }
        const qk_option& o = *option;
        const std::string key = o.key != nullptr ? o.key : "";
        const std::string def = o.default_value != nullptr ? o.default_value : "";
        const char* problem = nullptr;
        Value v;
        v.key = key;
        v.label = o.label != nullptr && !std::string_view(o.label).empty() ? o.label : key;
        v.type = o.type;
        v.min = o.min;
        v.max = o.max;
        v.defaultValue = def;
        if (o.struct_size < kOptionSizeV1 || o.reserved1 != nullptr) {
            problem = "declaration too small or reserved1 set";
        } else if (!isOptionKey(o.key)) {
            problem = "key missing or not [a-zA-Z0-9]+";
        } else if (std::ranges::find(kReserved, key) != kReserved.end() || key.starts_with("qk")) {
            problem = "the key is the host's own";
        } else if (o.type != QK_OPTION_INT && (o.min != 0 || o.max != 0)) {
            problem = "min and max must be 0 unless the type is INT";
        } else if (o.type == QK_OPTION_INT && (o.min < kInt32Min || o.max > kInt32Max)) {
            problem = "min and max must be within the int32 range";
        } else if (std::ranges::any_of(m_values, [&](const Value& x) { return x.key == key; })) {
            problem = "key repeated";
        } else if (o.type == QK_OPTION_BOOL) {
            const auto b = parseBool(def);
            problem = b ? nullptr : "default is not true or false";
            v.boolean = b.value_or(false);
        } else if (o.type == QK_OPTION_INT) {
            const auto n = parseInt(def);
            problem = o.min > o.max || !n || *n < o.min || *n > o.max
                          ? "min > max, or default not a whole number within them"
                          : nullptr;
            v.integer = n.value_or(0);
        } else if (o.type == QK_OPTION_STRING) {
            v.text = def;
        } else if (o.type == QK_OPTION_STRING_LIST) {
            v.items = parseList(def);
        } else {
            problem = "unknown type";
        }
        if (problem != nullptr) {
            warn("option " + std::to_string(i) + (key.empty() ? "" : " '" + key + "'") +
                 " ignored: " + problem);
            continue;
        }
        if (const std::string* text = setting(key)) {
            bool ok = true;
            switch (o.type) {
            case QK_OPTION_BOOL:
                if (const auto b = parseBool(*text)) {
                    v.boolean = *b;
                } else {
                    ok = false;
                }
                break;
            case QK_OPTION_INT:
                if (const auto n = parseInt(*text); n && *n >= o.min && *n <= o.max) {
                    v.integer = *n;
                } else {
                    ok = false;
                }
                break;
            case QK_OPTION_STRING:
                v.text = *text;
                break;
            default:
                v.items = parseList(*text);
                break;
            }
            if (!ok) {
                std::string message = key;
                message.append(": invalid value '").append(*text);
                message.append("'; using the default ").append(def);
                warn(message);
            }
        }
        m_values.push_back(std::move(v));
    }

    // The host's own keys.
    if (const std::string* text = setting("interval")) {
        if (const auto n = parseInt(*text); n && *n >= 1 && *n <= kMaxIntervalSeconds) {
            m_interval = static_cast<int>(*n);
        } else {
            std::string message = "interval: expected 1..";
            message += std::to_string(kMaxIntervalSeconds);
            message += " seconds; using the plugin's period";
            warn(message);
        }
    }
    if (const std::string* text = setting("chart")) {
        if (const auto b = parseBool(*text)) {
            m_chart = *b;
        } else {
            warn("chart: expected true or false");
        }
    }
    if (const std::string* text = setting("chartHeight")) {
        if (const auto n = parseInt(*text);
            n && (*n == 0 || (*n >= core::kMinChartHeight && *n <= kMaxChartHeight))) {
            m_chartHeight = static_cast<int>(*n);
        } else {
            std::string message = "chartHeight: expected 0 (the theme's) or 4..";
            message += std::to_string(kMaxChartHeight);
            warn(message);
        }
    }
    if (const std::string* text = setting("labels")) {
        m_labels = parseList(*text);
    }
}

void PluginOptions::warn(const std::string& message) const
{
    if (!m_report) {
        return;
    }
    qWarning("qkrellm: plugin '%s': %s", m_plugin.c_str(), message.c_str());
}

std::string PluginOptions::labelFor(const std::string& rowKey, const std::string& fallback) const
{
    for (const Item& item : m_labels) {
        if (item.name == rowKey && !item.label.empty()) {
            return item.label;
        }
    }
    return fallback;
}

void PluginOptions::checkLabels(const std::vector<std::string>& rowKeys) const
{
    for (const Item& item : m_labels) {
        if (std::ranges::find(rowKeys, item.name) == rowKeys.end()) {
            warn("labels: no row '" + item.name + "'");
        }
    }
}

const PluginOptions::Value* PluginOptions::find(const char* key, std::uint32_t type) const
{
    if (!m_active || std::this_thread::get_id() != m_thread || key == nullptr) {
        return nullptr;
    }
    const auto it = std::ranges::find_if(
        m_values, [&](const Value& v) { return v.type == type && v.key == key; });
    return it == m_values.end() ? nullptr : &*it;
}

void PluginOptions::install(qk_host_api& host)
{
    host.config_bool = &configBool;
    host.config_int = &configInt;
    host.config_string = &configString;
    host.config_list_count = &configListCount;
    host.config_list_name = &configListName;
    host.config_list_label = &configListLabel;
}

namespace {

const PluginOptions* optionsOf(const qk_config* config)
{
    return config != nullptr ? config->options : nullptr;
}

} // namespace

std::int32_t PluginOptions::configBool(const qk_config* config, const char* key,
                                       std::int32_t* out) noexcept
{
    const auto* self = optionsOf(config);
    const Value* v = self != nullptr ? self->find(key, QK_OPTION_BOOL) : nullptr;
    if (v == nullptr || out == nullptr) {
        return QK_ERROR;
    }
    *out = v->boolean ? 1 : 0;
    return QK_OK;
}

std::int32_t PluginOptions::configInt(const qk_config* config, const char* key,
                                      std::int64_t* out) noexcept
{
    const auto* self = optionsOf(config);
    const Value* v = self != nullptr ? self->find(key, QK_OPTION_INT) : nullptr;
    if (v == nullptr || out == nullptr) {
        return QK_ERROR;
    }
    *out = v->integer;
    return QK_OK;
}

const char* PluginOptions::configString(const qk_config* config, const char* key) noexcept
{
    const auto* self = optionsOf(config);
    const Value* v = self != nullptr ? self->find(key, QK_OPTION_STRING) : nullptr;
    return v != nullptr ? v->text.c_str() : nullptr;
}

std::int32_t PluginOptions::configListCount(const qk_config* config, const char* key) noexcept
{
    const auto* self = optionsOf(config);
    const Value* v = self != nullptr ? self->find(key, QK_OPTION_STRING_LIST) : nullptr;
    return v != nullptr ? static_cast<std::int32_t>(v->items.size()) : -1;
}

const char* PluginOptions::configListName(const qk_config* config, const char* key,
                                          std::int32_t index) noexcept
{
    const auto* self = optionsOf(config);
    const Value* v = self != nullptr ? self->find(key, QK_OPTION_STRING_LIST) : nullptr;
    if (v == nullptr || index < 0 || static_cast<std::size_t>(index) >= v->items.size()) {
        return nullptr;
    }
    return v->items[static_cast<std::size_t>(index)].name.c_str();
}

const char* PluginOptions::configListLabel(const qk_config* config, const char* key,
                                           std::int32_t index) noexcept
{
    const auto* self = optionsOf(config);
    const Value* v = self != nullptr ? self->find(key, QK_OPTION_STRING_LIST) : nullptr;
    if (v == nullptr || index < 0 || static_cast<std::size_t>(index) >= v->items.size()) {
        return nullptr;
    }
    return v->items[static_cast<std::size_t>(index)].label.c_str();
}

} // namespace qk::pluginhost
