// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/config.h"

#include <cstddef>
#include <vector>

namespace qk::core {
class MetricRegistry;
class Sampler;
} // namespace qk::core

namespace qk::ui {
class MainWindow;
} // namespace qk::ui

namespace qk::app {

struct LayoutResult
{
    std::vector<core::PanelKind> built; ///< kinds that produced >= 1 panel, in stack order
    std::size_t panelCount = 0;
};

/// Creates the monitors the enabled kinds need (added to `sampler`) and their panels (added
/// to `window`) in config.order. Kinds whose source is missing (no battery, no swap, no
/// disks, no load file) are skipped silently. Setup time only (allocates).
LayoutResult buildLayout(const core::Config& config, core::MetricRegistry& registry,
                         core::Sampler& sampler, ui::MainWindow& window);

} // namespace qk::app
