// SPDX-License-Identifier: GPL-3.0-or-later
#include "pluginhost/plugininstances.h"

#include <algorithm>
#include <utility>

namespace qk::pluginhost {

PluginInstances::~PluginInstances()
{
    // Stop every slow worker first: stuck ones are then waited for together.
    for (const Entry& entry : m_entries) {
        entry.monitor->requestStop();
    }
}

void PluginInstances::beginBuild()
{
    m_loader.forgetFailures();
    for (Entry& entry : m_entries) {
        entry.used = false;
    }
}

std::shared_ptr<PluginMonitor> PluginInstances::acquire(const std::string& name,
                                                        const core::PluginSettings& settings,
                                                        core::MetricRegistry& registry,
                                                        std::chrono::milliseconds tick)
{
    const auto found =
        std::ranges::find_if(m_entries, [&](const Entry& e) { return e.name == name; });
    if (found != m_entries.end()) {
        if (found->settings == settings) {
            found->used = true;
            return found->monitor;
        }
        m_entries.erase(found); // destroyed before its successor is created
    }
    const auto plugin = m_loader.load(name);
    if (plugin == nullptr) {
        return nullptr;
    }
    std::shared_ptr<PluginMonitor> monitor =
        PluginMonitor::create(plugin, registry, tick, settings, m_limits);
    if (!monitor) {
        return nullptr;
    }
    ++m_creations;
    m_entries.push_back({.name = name, .settings = settings, .monitor = monitor, .used = true});
    return monitor;
}

void PluginInstances::endBuild()
{
    for (const Entry& entry : m_entries) {
        if (!entry.used) {
            entry.monitor->requestStop();
        }
    }
    std::erase_if(m_entries, [](const Entry& e) { return !e.used; });
}

} // namespace qk::pluginhost
