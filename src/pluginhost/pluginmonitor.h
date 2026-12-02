// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/metricregistry.h"
#include "core/monitor.h"
#include "pluginhost/plugincontext.h"
#include "pluginhost/pluginloader.h"
#include "pluginhost/pluginoptions.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace qk::pluginhost {

/// Time limits for slow plugins (QK_PLUGIN_SLOW); tests shorten them.
struct PluginLimits
{
    std::chrono::milliseconds stopWait{2000};    ///< destroying waits this long for sample()
    std::chrono::milliseconds longSample{30000}; ///< then one "still running" warning
};

/// One plugin instance as a core::Monitor: create() declares its rows (each a metric
/// "plugin.<name>.<key>", registered only once create() succeeded), sample() publishes their
/// values. The plugin's pushes land in its PluginContext; this monitor publishes them to the
/// registry on the main thread — right after the plugin's sample() for normal plugins, at the
/// first tick after it returned for slow ones, whose sample() runs on a worker thread of
/// their own (one round at a time: a round due while one runs is skipped, NaN). A row not
/// pushed, or every row when sample() fails, gets NaN ("--") for that round, so charts stay
/// aligned in time. Host functions called from any other thread are ignored. A C++
/// exception escaping the plugin counts as a failure.
class PluginMonitor final : public core::Monitor
{
public:
    static constexpr int kErrorsBeforeWarning = 10;
    static constexpr std::size_t kMaxRows = 64;
    static constexpr std::uint32_t kMaxImageSide = 256;          ///< IMAGE rows, logical px
    static constexpr std::uint32_t kMaxPngBytes = 1U << 20U;     ///< set_image_png
    static constexpr std::uint32_t kMaxRgbaStride = 64U * 1024U; ///< set_image_rgba, bytes
    static constexpr std::uint32_t kMaxRgbaSide = 1024; ///< pictures (PNG or RGBA), px a side

    using Row = PluginContext::Row;

    /// nullptr after one warning when create() fails or declares no row.
    /// `settings`: the plugin's [plugin.<name>] section (validated by PluginOptions).
    [[nodiscard]] static std::unique_ptr<PluginMonitor>
    create(std::shared_ptr<const PluginLoader::Loaded> plugin, core::MetricRegistry& registry,
           std::chrono::milliseconds tick, const core::PluginSettings& settings = {},
           PluginLimits limits = {});
    /// Slow plugins: waits at most PluginLimits::stopWait for a running sample(); after that
    /// the instance is abandoned (no destroy(), the library stays loaded) with one warning.
    ~PluginMonitor() override;
    PluginMonitor(const PluginMonitor&) = delete;
    PluginMonitor& operator=(const PluginMonitor&) = delete;
    PluginMonitor(PluginMonitor&&) = delete;
    PluginMonitor& operator=(PluginMonitor&&) = delete;

    void sample() override;
    /// Slow plugins: asks the worker to stop without waiting (idempotent; nothing for other
    /// plugins). The destructor's stopWait counts from the first request, so stopping
    /// several instances first and then destroying them waits about one stopWait in all.
    void requestStop() noexcept;
    /// 1: the monitor counts its own period, so the first round runs on the first tick
    /// (and a slow plugin's results are published at the next one).
    [[nodiscard]] int periodTicks() const override { return 1; }
    /// The plugin's period in ticks (period_ms or the interval option).
    [[nodiscard]] int samplePeriodTicks() const { return m_periodTicks; }

    [[nodiscard]] const std::string& name() const { return m_context->name(); }
    [[nodiscard]] const std::vector<Row>& rows() const { return m_context->rows; }
    [[nodiscard]] bool slow() const { return m_slow; }
    /// The text set_text() gave the row (published); empty = none (the declared label, or
    /// nothing for a TEXT row).
    [[nodiscard]] std::u16string_view text(std::size_t row) const;
    /// The row's picture (published; kind None until the plugin sends one).
    [[nodiscard]] const PluginImage& image(std::size_t row) const;
    /// A slow sample() is running or requested (tests).
    [[nodiscard]] bool sampling() const;
    /// The plugin's sample() has been entered and has not returned yet (tests: a stop
    /// requested before the worker picks the round up is not a stuck sample()).
    [[nodiscard]] bool insideSample() const;
    /// Tests: blocks until a running slow sample() returns or `timeout` passes; true if idle.
    bool waitIdle(std::chrono::milliseconds timeout);

private:
    PluginMonitor(std::shared_ptr<const PluginLoader::Loaded> plugin,
                  core::MetricRegistry& registry, std::chrono::milliseconds tick,
                  PluginLimits limits);

    void sampleSlow();
    /// Pushes the staged values (NaN for rows not pushed, all NaN on failure) and counts
    /// failures.
    void publish(std::int32_t status) noexcept;
    void pushNone() noexcept;
    void destroyInstance() noexcept;

    std::shared_ptr<PluginContext> m_context;
    std::unique_ptr<PluginOptions> m_options;
    core::MetricRegistry* m_registry;
    PluginLimits m_limits;
    std::thread m_worker;                                  ///< slow plugins only
    std::chrono::steady_clock::time_point m_stopRequested; ///< epoch = not requested
    bool m_slow = false;
    bool m_longWarned = false;
    int m_periodTicks = 1;
    int m_countdown = 0; ///< ticks until the next round is due
    int m_errors = 0;
};

} // namespace qk::pluginhost
