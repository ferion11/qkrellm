// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/config.h"
#include "core/metricregistry.h"
#include "pluginhost/pluginloader.h"
#include "pluginhost/pluginmonitor.h"

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace qk::pluginhost {

/// The running plugin instances, kept between layout rebuilds (Apply): an instance whose
/// [plugin.<name>] settings did not change is reused with its state (and a slow plugin's
/// thread), so a theme or order change neither restarts it nor waits for it. Owns the
/// loader. Always used with the same MetricRegistry (an instance keeps its metric handles).
/// Setup time only (allocates).
class PluginInstances
{
public:
    explicit PluginInstances(PluginLimits limits = {})
        : m_limits(limits)
    {}
    ~PluginInstances();
    PluginInstances(const PluginInstances&) = delete;
    PluginInstances& operator=(const PluginInstances&) = delete;
    PluginInstances(PluginInstances&&) = delete;
    PluginInstances& operator=(PluginInstances&&) = delete;

    [[nodiscard]] PluginLoader& loader() { return m_loader; }

    /// Starts a rebuild: forgets load failures (a missing plugin may have been installed
    /// meanwhile) and marks every instance unused.
    void beginBuild();
    /// The kept instance when `settings` equal the ones it was created with; otherwise the
    /// old one is destroyed first, then a new one created. nullptr on failure (not kept).
    [[nodiscard]] std::shared_ptr<PluginMonitor> acquire(const std::string& name,
                                                         const core::PluginSettings& settings,
                                                         core::MetricRegistry& registry,
                                                         std::chrono::milliseconds tick);
    /// Destroys the instances not acquired since beginBuild().
    void endBuild();

    /// Instances created so far (tests).
    [[nodiscard]] std::size_t creations() const { return m_creations; }
    /// Live instances (tests).
    [[nodiscard]] std::size_t size() const { return m_entries.size(); }

private:
    struct Entry
    {
        std::string name;
        core::PluginSettings settings;
        std::shared_ptr<PluginMonitor> monitor;
        bool used = false;
    };

    PluginLoader m_loader; ///< first: the libraries outlive the instances
    PluginLimits m_limits;
    std::vector<Entry> m_entries;
    std::size_t m_creations = 0;
};

} // namespace qk::pluginhost
