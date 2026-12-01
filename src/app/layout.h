// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/config.h"

#include <cstddef>
#include <string>
#include <vector>

namespace qk::core {
class MetricRegistry;
class Sampler;
} // namespace qk::core

namespace qk::ui {
class MainWindow;
} // namespace qk::ui

namespace qk::pluginhost {
class PluginLoader;
} // namespace qk::pluginhost

namespace qk::app {

struct LayoutResult
{
    std::vector<core::PanelKind> built; ///< kinds that produced >= 1 panel, in stack order
    std::vector<std::string> plugins;   ///< plugins that produced rows, in stack order
    std::size_t panelCount = 0;
};

/// Creates the monitors the enabled kinds need (added to `sampler`) and their panels (added
/// to `window`) in config.order. Kinds whose source is missing (no battery, no swap, no
/// disks, no load file) are skipped silently. Plugins in config.plugins are loaded through
/// `plugins` (which must outlive the sampler's monitors) and placed after the kind they
/// follow; without a loader, or with none enabled, no plugin is looked for. A plugin that
/// cannot be loaded or created is reported and skipped. Setup time only (allocates).
LayoutResult buildLayout(const core::Config& config, core::MetricRegistry& registry,
                         core::Sampler& sampler, ui::MainWindow& window,
                         pluginhost::PluginLoader* plugins = nullptr);

} // namespace qk::app
