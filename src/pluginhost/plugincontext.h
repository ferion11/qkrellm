// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/metricregistry.h"
#include "pluginhost/pluginloader.h"
#include "pluginhost/utf8.h"

#include <qkrellm/plugin.h>

#include <array>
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

/// A picture of an IMAGE row (set_image_png / set_image_rgba), as the plugin sent it: the
/// host keeps bytes; the window decodes and scales them once per change.
struct PluginImage
{
    enum class Kind : std::uint8_t { None, Png, Rgba };
    Kind kind = Kind::None;
    std::uint32_t width = 0; ///< Rgba only (a PNG says its own size)
    std::uint32_t height = 0;
    std::vector<std::uint8_t> bytes; ///< the PNG file, or tight RGBA (4 * width * height)
    std::uint64_t generation = 0;    ///< grows on every published change
};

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
        double chartMax = 0.0;        ///< 0 = automatic scale
        int chartHeight = 0;          ///< px; 0 = the theme's (option chartHeight)
        std::uint32_t imageWidth = 0; ///< IMAGE rows: logical px
        std::uint32_t imageHeight = 0;
        core::MetricHandle metric = 0; ///< only rows with hasMetric()

        /// TEXT and IMAGE rows have no value history.
        [[nodiscard]] bool hasMetric() const
        {
            return format != QK_FORMAT_TEXT && format != QK_FORMAT_IMAGE;
        }
    };

    /// set_text() of one row: staged by the sampling thread, published on the main thread.
    struct TextSlot
    {
        std::array<char16_t, kMaxTextUnits> staged{};
        std::array<char16_t, kMaxTextUnits> shown{};
        std::uint8_t stagedLength = 0;
        std::uint8_t shownLength = 0;
        bool set = false; ///< during the current sample()
    };

    std::shared_ptr<const PluginLoader::Loaded> plugin; ///< keeps the library loaded
    qk_host_api host{};
    void* instance = nullptr;
    std::vector<Row> rows; ///< fixed once create() returned

    // Written by the sampling thread during sample(), read by the main thread afterwards
    // (a slow plugin hands them over under `mutex`). Sized when create() succeeded.
    std::vector<float> staged;
    std::vector<std::uint8_t> pushed;
    std::vector<TextSlot> texts;
    // IMAGE rows (others stay empty): staged by the sampling thread, swapped into `images`
    // on the main thread (no copy there).
    std::vector<PluginImage> stagedImages;
    std::vector<PluginImage> images;
    std::vector<std::uint8_t> imageSet; ///< during the current sample()

    std::atomic<Phase> phase{Phase::Idle};
    std::atomic<std::thread::id> caller; ///< the thread allowed to call the host now
    std::atomic<bool> addRowMisuseLogged{false};
    std::atomic<bool> pushMisuseLogged{false};
    std::atomic<bool> pushToTextLogged{false};
    std::atomic<bool> setTextMisuseLogged{false}; ///< wrong thread or phase
    std::atomic<bool> setTextRowLogged{false};    ///< unknown row
    std::atomic<bool> imageMisuseLogged{false};   ///< wrong thread or phase
    std::atomic<bool> notImageLogged{false};
    std::atomic<bool> notPngLogged{false};
    std::atomic<bool> pngTooBigLogged{false};
    std::atomic<bool> pngSizeLogged{false};
    std::atomic<bool> badRgbaLogged{false};
    std::atomic<bool> imageMemoryLogged{false};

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
