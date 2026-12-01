// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/metricregistry.h"
#include "core/monitor.h"
#include "sensors/procfile.h"
#include "sensors/wireless.h"

#include <memory>
#include <string>
#include <vector>

namespace qk::core {

/// WiFi signal level (dBm) from /proc/net/wireless, every tick (one small file).
/// `interfaces` non-empty: one row per name, in order, metric "wifi.<name>.level".
/// Empty: one automatic row, metric "wifi.level", following whichever interface the file
/// lists first at each sample; its name is the one listed at construction ("" if none).
/// A row pushes NaN ("--") when its interface is not listed, not associated (level not
/// updated), reports a relative level rather than dBm, or the file cannot be read.
class WifiMonitor final : public Monitor
{
public:
    explicit WifiMonitor(MetricRegistry& registry, const std::vector<std::string>& interfaces = {},
                         const char* path = "/proc/net/wireless");
    ~WifiMonitor() override;
    WifiMonitor(const WifiMonitor&) = delete;
    WifiMonitor& operator=(const WifiMonitor&) = delete;
    WifiMonitor(WifiMonitor&&) = delete;
    WifiMonitor& operator=(WifiMonitor&&) = delete;

    void sample() override;

    struct Row
    {
        std::string name; ///< configured name; automatic row: listed at construction, or ""
        MetricHandle level = 0;
    };

    [[nodiscard]] const std::vector<Row>& rows() const { return m_rows; }
    /// The file could be opened at construction.
    [[nodiscard]] bool isValid() const { return m_file.isOpen(); }

private:
    bool read();

    MetricRegistry* m_registry;
    sensors::ProcFile m_file;
    std::unique_ptr<sensors::Wireless> m_current; // allocated once
    std::vector<Row> m_rows;
    bool m_automatic;
};

} // namespace qk::core
