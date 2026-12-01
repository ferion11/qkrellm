// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/metricregistry.h"
#include "core/monitor.h"
#include "pluginhost/pluginloader.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace qk::pluginhost {

/// One plugin instance as a core::Monitor: create() declares its rows (each a metric
/// "plugin.<name>.<row>"), sample() pushes their values. Every call into the plugin happens
/// on the thread that owns this object. A row not pushed during a sample(), or every row
/// when sample() fails, gets NaN ("--") for that round, so charts stay aligned in time.
class PluginMonitor final : public core::Monitor
{
public:
    static constexpr int kErrorsBeforeWarning = 10;
    static constexpr std::size_t kMaxRows = 64;

    struct Row
    {
        std::string label;
        std::uint32_t format = QK_FORMAT_NUMBER; ///< qk_format (unknown ones -> NUMBER)
        bool chart = false;
        double chartMax = 0.0; ///< 0 = automatic scale
        core::MetricHandle metric = 0;
        bool pushed = false; ///< during the current sample()
    };

    /// nullptr after one warning when create() fails or declares no row.
    [[nodiscard]] static std::unique_ptr<PluginMonitor> create(const PluginLoader::Loaded& plugin,
                                                               core::MetricRegistry& registry,
                                                               std::chrono::milliseconds tick);
    ~PluginMonitor() override;
    PluginMonitor(const PluginMonitor&) = delete;
    PluginMonitor& operator=(const PluginMonitor&) = delete;
    PluginMonitor(PluginMonitor&&) = delete;
    PluginMonitor& operator=(PluginMonitor&&) = delete;

    void sample() override;
    [[nodiscard]] int periodTicks() const override { return m_periodTicks; }

    [[nodiscard]] const std::string& name() const { return m_plugin->name; }
    [[nodiscard]] const std::vector<Row>& rows() const { return m_rows; }

private:
    enum class Phase : std::uint8_t { Idle, Create, Sample };

    PluginMonitor(const PluginLoader::Loaded& plugin, core::MetricRegistry& registry,
                  std::chrono::milliseconds tick);

    static void hostLog(void* ctx, qk_log_level level, const char* message) noexcept;
    static std::int32_t hostAddRow(void* ctx, const qk_row_desc* row) noexcept;
    static void hostPush(void* ctx, std::int32_t row, double value) noexcept;
    static const char* hostPluginDir(void* ctx) noexcept;

    const PluginLoader::Loaded* m_plugin;
    core::MetricRegistry* m_registry;
    qk_host_api m_host{};
    void* m_instance = nullptr;
    std::vector<Row> m_rows;
    Phase m_phase = Phase::Idle;
    int m_periodTicks = 1;
    int m_errors = 0;
    bool m_misuseLogged = false;
};

} // namespace qk::pluginhost
