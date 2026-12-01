// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/monitors/wifimonitor.h"

#include <limits>

namespace qk::core {

namespace {

constexpr std::size_t kCapacity = 1024; // header + a few interfaces (~80 bytes each)

/// The level in dBm, or NaN: not updated (not associated), or not a dBm value (relative
/// levels are positive).
float levelOf(const sensors::WirelessInterface& itf)
{
    return itf.levelUpdated && itf.level < 0 ? static_cast<float>(itf.level)
                                             : std::numeric_limits<float>::quiet_NaN();
}

} // namespace

WifiMonitor::WifiMonitor(MetricRegistry& registry, const std::vector<std::string>& interfaces,
                         const char* path)
    : m_registry(&registry)
    , m_file(path, kCapacity)
    , m_current(std::make_unique<sensors::Wireless>())
    , m_automatic(interfaces.empty())
{
    if (m_automatic) {
        std::string name;
        if (read() && m_current->count > 0) {
            name = std::string(m_current->interfaces[0].name());
        }
        m_rows.push_back({
            .name = std::move(name),
            .level = registry.add({.id = "wifi.level", .label = "WiFi", .unit = MetricUnit::Dbm}),
        });
        return;
    }
    for (const std::string& name : interfaces) {
        m_rows.push_back({
            .name = name,
            .level = registry.add({
                .id = "wifi." + name + ".level",
                .label = name,
                .unit = MetricUnit::Dbm,
            }),
        });
    }
}

WifiMonitor::~WifiMonitor() = default;

bool WifiMonitor::read()
{
    const auto text = m_file.read();
    const auto parsed = text ? sensors::parseWireless(*text) : std::nullopt;
    if (!parsed) {
        m_current->count = 0;
        return false;
    }
    *m_current = *parsed;
    return true;
}

void WifiMonitor::sample()
{
    constexpr float kNone = std::numeric_limits<float>::quiet_NaN();
    (void)read(); // on failure count is 0: every row shows "--"
    if (m_automatic) {
        const float level = m_current->count > 0 ? levelOf(m_current->interfaces[0]) : kNone;
        m_registry->push(m_rows.front().level, level);
        return;
    }
    for (const Row& row : m_rows) {
        const auto i = m_current->find(row.name);
        m_registry->push(row.level, i ? levelOf(m_current->interfaces.at(*i)) : kNone);
    }
}

} // namespace qk::core
