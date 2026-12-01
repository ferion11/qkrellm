// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/metricregistry.h"
#include "pluginhost/pluginloader.h"

#include <qkrellm/plugin.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace qk::pluginhost {

/// Everything a plugin instance can reach through its qk_host_api (`host_ctx` points here).
/// Owned through a shared_ptr by its PluginMonitor; a slow instance abandoned while its
/// sample() still runs keeps its context alive for good (the late sample() pushes into it).
/// Values pushed by the plugin go to `staged`/`pushed` only; the monitor publishes them to
/// the MetricRegistry on the main thread.
struct PluginContext
{
    enum class Phase : std::uint8_t { Idle, Create, Sample };

    struct Row
    {
        std::string key;
        std::string label;
        std::uint32_t format = QK_FORMAT_NUMBER; ///< qk_format (unknown ones -> NUMBER)
        bool chart = false;
        double chartMax = 0.0; ///< 0 = automatic scale
        int chartHeight = 0;   ///< px; 0 = the theme's (option chartHeight)
        core::MetricHandle metric = 0;
    };

    std::shared_ptr<const PluginLoader::Loaded> plugin; ///< keeps the library loaded
    qk_host_api host{};
    void* instance = nullptr;
    std::vector<Row> rows; ///< fixed once create() returned

    // Written by the sampling thread during sample(), read by the main thread afterwards
    // (a slow plugin hands them over under `mutex`). Sized when create() succeeded.
    std::vector<float> staged;
    std::vector<std::uint8_t> pushed;

    std::atomic<Phase> phase{Phase::Idle};
    std::atomic<std::thread::id> caller; ///< the thread allowed to call the host now
    std::atomic<bool> addRowMisuseLogged{false};
    std::atomic<bool> pushMisuseLogged{false};

    // Slow plugins: the worker thread's hand-over, all guarded by `mutex`.
    std::mutex mutex;
    std::condition_variable wake;
    bool startRequested = false;
    bool running = false;     ///< a sample() was requested and has not returned
    bool resultReady = false; ///< staged values of a finished sample() not yet published
    bool stop = false;
    std::int32_t status = QK_OK;
    std::chrono::steady_clock::time_point started;

    [[nodiscard]] const std::string& name() const { return plugin->name; }
};

} // namespace qk::pluginhost
