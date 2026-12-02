// SPDX-License-Identifier: GPL-3.0-or-later
#include "pluginhost/pluginmonitor.h"

#include "core/config.h"
#include "pluginhost/abisizes.h"

#include <QtGlobal>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <limits>
#include <span>
#include <string_view>
#include <system_error>

namespace qk::pluginhost {

namespace {

constexpr float kNone = std::numeric_limits<float>::quiet_NaN();

core::MetricUnit unitOf(std::uint32_t format)
{
    switch (format) {
    case QK_FORMAT_PERCENT:
        return core::MetricUnit::Fraction;
    case QK_FORMAT_CELSIUS:
        return core::MetricUnit::Celsius;
    case QK_FORMAT_RPM:
        return core::MetricUnit::Rpm;
    case QK_FORMAT_BYTES:
        return core::MetricUnit::Bytes;
    case QK_FORMAT_BYTES_PER_SECOND:
        return core::MetricUnit::BytesPerSecond;
    case QK_FORMAT_HERTZ:
        return core::MetricUnit::Hertz;
    case QK_FORMAT_MILLISECONDS:
        return core::MetricUnit::Milliseconds;
    case QK_FORMAT_DBM:
        return core::MetricUnit::Dbm;
    default:
        return core::MetricUnit::Count;
    }
}

bool knownFormat(std::uint32_t format)
{
    return format <= QK_FORMAT_IMAGE;
}

/// Calls into the plugin with a C++ exception boundary (a C++ plugin not using plugin.hpp
/// may throw); an exception counts as QK_ERROR.
template<typename Call>
std::int32_t guarded(const Call& call) noexcept
{
    try {
        return call();
    } catch (...) {
        return QK_ERROR;
    }
}

using Phase = PluginContext::Phase;

/// Reports a misuse once per kind (`flag`); false when the call must be ignored.
bool allowed(const PluginContext& ctx, Phase phase, std::atomic<bool>& flag,
             const char* what) noexcept
{
    const bool ok = ctx.phase.load() == phase && std::this_thread::get_id() == ctx.caller.load();
    if (!ok && !flag.exchange(true)) {
        qWarning("qkrellm: plugin '%s': %s ignored (only from the thread inside %s)",
                 ctx.name().c_str(), what, phase == Phase::Create ? "create()" : "sample()");
    }
    return ok;
}

// NOLINTNEXTLINE(misc-const-correctness): the ABI fixes the signature
void hostLog(void* ctx, std::uint32_t level, const char* message) noexcept
{
    const char* name = static_cast<const PluginContext*>(ctx)->name().c_str();
    const char* text = message != nullptr ? message : "";
    switch (level) {
    case QK_LOG_DEBUG:
        qDebug("qkrellm: plugin '%s': %s", name, text);
        break;
    case QK_LOG_INFO:
        qInfo("qkrellm: plugin '%s': %s", name, text);
        break;
    case QK_LOG_ERROR:
        qCritical("qkrellm: plugin '%s': %s", name, text);
        break;
    default:
        qWarning("qkrellm: plugin '%s': %s", name, text);
        break;
    }
}

std::int32_t hostAddRow(void* ctx, const qk_row_desc* row) noexcept
{
    auto& self = *static_cast<PluginContext*>(ctx);
    if (!allowed(self, Phase::Create, self.addRowMisuseLogged, "add_row()")) {
        return -1;
    }
    const char* problem = nullptr;
    if (row == nullptr || row->struct_size < kRowDescSizeV1) {
        problem = "missing or too small";
    } else if (row->reserved0 != 0 || (row->flags & QK_FLAGS_REQUIRED & ~QK_ROW_CHART) != 0) {
        problem = "reserved0 or unknown flags set";
    } else if (row->label == nullptr || std::string_view(row->label).empty()) {
        problem = "no label";
    } else if (row->key == nullptr || !core::isValidPluginName(row->key)) {
        problem = "key missing or not [a-z0-9-]+";
    } else if (std::ranges::any_of(
                   self.rows, [&](const PluginContext::Row& r) { return r.key == row->key; })) {
        problem = "key repeated";
    } else if (!std::isfinite(row->chart_max) || row->chart_max < 0.0) {
        problem = "chart_max negative or not finite";
    } else if (self.rows.size() >= PluginMonitor::kMaxRows) {
        problem = "too many rows";
    } else if ((row->format == QK_FORMAT_TEXT || row->format == QK_FORMAT_IMAGE) &&
               (row->flags & QK_ROW_CHART) != 0) {
        problem = "chart on a text or picture row";
    } else if (row->format == QK_FORMAT_IMAGE &&
               (row->image_width < 1 || row->image_width > PluginMonitor::kMaxImageSide ||
                row->image_height < 1 || row->image_height > PluginMonitor::kMaxImageSide)) {
        problem = "picture size missing or above 256";
    } else if (row->format != QK_FORMAT_IMAGE &&
               (row->image_width != 0 || row->image_height != 0)) {
        problem = "picture size on a non-picture row";
    }
    if (problem != nullptr) {
        qWarning("qkrellm: plugin '%s': add_row() rejected: %s", self.name().c_str(), problem);
        return -1;
    }
    try {
        std::uint32_t format = row->format;
        if (!knownFormat(format)) {
            qWarning("qkrellm: plugin '%s': unknown format %u; shown as a number",
                     self.name().c_str(), format);
            format = QK_FORMAT_NUMBER;
        }
        self.rows.push_back({
            .key = row->key,
            .label = row->label,
            .format = format,
            .chart = (row->flags & QK_ROW_CHART) != 0,
            .chartMax = row->chart_max,
            .imageWidth = row->image_width,
            .imageHeight = row->image_height,
        });
        return static_cast<std::int32_t>(self.rows.size() - 1);
    } catch (...) {
        return -1;
    }
}

void hostPush(void* ctx, std::int32_t row, double value) noexcept
{
    auto& self = *static_cast<PluginContext*>(ctx);
    if (!allowed(self, Phase::Sample, self.pushMisuseLogged, "push()")) {
        return;
    }
    if (row < 0 || static_cast<std::size_t>(row) >= self.rows.size()) {
        if (!self.pushMisuseLogged.exchange(true)) {
            qWarning("qkrellm: plugin '%s': push() to an unknown row ignored", self.name().c_str());
        }
        return;
    }
    const auto index = static_cast<std::size_t>(row);
    if (!self.rows[index].hasMetric()) {
        if (!self.pushToTextLogged.exchange(true)) {
            qWarning("qkrellm: plugin '%s': push() to a text or picture row ignored",
                     self.name().c_str());
        }
        return;
    }
    if (self.pushed[index] != 0) {
        return; // one value per row and round: the first wins
    }
    self.pushed[index] = 1;
    // Float storage: out-of-range values are clamped (the cast would be undefined),
    // infinities and NaN mean "no value".
    self.staged[index] =
        std::isfinite(value)
            ? static_cast<float>(std::clamp(value, -double{FLT_MAX}, double{FLT_MAX}))
            : kNone;
}

void hostSetText(void* ctx, std::int32_t row, const char* utf8) noexcept
{
    auto& self = *static_cast<PluginContext*>(ctx);
    if (!allowed(self, Phase::Sample, self.setTextMisuseLogged, "set_text()")) {
        return;
    }
    if (row < 0 || static_cast<std::size_t>(row) >= self.rows.size()) {
        if (!self.setTextRowLogged.exchange(true)) {
            qWarning("qkrellm: plugin '%s': set_text() to an unknown row ignored",
                     self.name().c_str());
        }
        return;
    }
    PluginContext::TextSlot& slot = self.texts[static_cast<std::size_t>(row)];
    slot.stagedLength = static_cast<std::uint8_t>(
        utf8ToUtf16(utf8 != nullptr ? std::string_view(utf8) : std::string_view(), slot.staged));
    slot.set = true;
}

/// Logs `what` once per kind (`flag`).
void warnOnce(const PluginContext& ctx, std::atomic<bool>& flag, const char* what) noexcept
{
    if (!flag.exchange(true)) {
        qWarning("qkrellm: plugin '%s': %s", ctx.name().c_str(), what);
    }
}

/// The staged picture of IMAGE row `row`, or nullptr after a warning (`call` names the
/// function in it).
PluginImage* imageSlot(PluginContext& self, std::int32_t row, const char* call) noexcept
{
    if (row < 0 || static_cast<std::size_t>(row) >= self.rows.size() ||
        self.rows[static_cast<std::size_t>(row)].format != QK_FORMAT_IMAGE) {
        if (!self.notImageLogged.exchange(true)) {
            qWarning("qkrellm: plugin '%s': %s ignored: not an IMAGE row", self.name().c_str(),
                     call);
        }
        return nullptr;
    }
    return &self.stagedImages[static_cast<std::size_t>(row)];
}

void hostSetImagePng(void* ctx, std::int32_t row, const void* data, std::uint32_t size) noexcept
{
    auto& self = *static_cast<PluginContext*>(ctx);
    if (!allowed(self, Phase::Sample, self.imageMisuseLogged, "set_image_png()")) {
        return;
    }
    PluginImage* slot = imageSlot(self, row, "set_image_png()");
    if (slot == nullptr) {
        return;
    }
    static constexpr std::array<std::uint8_t, 8> kSignature{
        0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n',
    };
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    if (size > PluginMonitor::kMaxPngBytes) {
        warnOnce(self, self.pngTooBigLogged, "set_image_png() ignored: larger than 1 MiB");
        return;
    }
    if (bytes == nullptr || size < kSignature.size() ||
        !std::equal(kSignature.begin(), kSignature.end(), bytes)) {
        warnOnce(self, self.notPngLogged, "set_image_png() ignored: not a PNG file");
        return;
    }
    // The pixel size from the IHDR chunk (always first): a small file may declare a huge
    // picture, and decoding it in the window would cost width * height * 4 bytes.
    const std::span<const std::uint8_t> head(bytes, size);
    const auto be32 = [&head](std::size_t at) {
        return (std::uint32_t{head[at]} << 24U) | (std::uint32_t{head[at + 1]} << 16U) |
               (std::uint32_t{head[at + 2]} << 8U) | std::uint32_t{head[at + 3]};
    };
    if (size < 24 || head[12] != 'I' || head[13] != 'H' || head[14] != 'D' || head[15] != 'R') {
        warnOnce(self, self.notPngLogged, "set_image_png() ignored: not a PNG file");
        return;
    }
    const std::uint32_t width = be32(16);
    const std::uint32_t height = be32(20);
    if (width < 1 || width > PluginMonitor::kMaxRgbaSide || height < 1 ||
        height > PluginMonitor::kMaxRgbaSide) {
        warnOnce(self, self.pngSizeLogged, "set_image_png() ignored: picture size outside 1..1024");
        return;
    }
    try {
        const std::span<const std::uint8_t> file(bytes, size);
        slot->bytes.assign(file.begin(), file.end()); // a picture change may allocate
    } catch (...) {
        warnOnce(self, self.imageMemoryLogged, "picture ignored: out of memory");
        return;
    }
    slot->kind = PluginImage::Kind::Png;
    slot->width = 0;
    slot->height = 0;
    self.imageSet[static_cast<std::size_t>(row)] = 1;
}

void hostSetImageRgba(void* ctx, std::int32_t row, std::uint32_t width, std::uint32_t height,
                      std::uint32_t stride, const void* pixels) noexcept
{
    auto& self = *static_cast<PluginContext*>(ctx);
    if (!allowed(self, Phase::Sample, self.imageMisuseLogged, "set_image_rgba()")) {
        return;
    }
    PluginImage* slot = imageSlot(self, row, "set_image_rgba()");
    if (slot == nullptr) {
        return;
    }
    constexpr std::uint32_t kMax = PluginMonitor::kMaxRgbaSide;
    if (pixels == nullptr || width < 1 || width > kMax || height < 1 || height > kMax ||
        stride < 4 * width || stride > PluginMonitor::kMaxRgbaStride) {
        warnOnce(self, self.badRgbaLogged,
                 "set_image_rgba() ignored: size outside 1..1024, or stride below 4 * width or "
                 "above 64 KiB");
        return;
    }
    const std::size_t line = std::size_t{4} * width;
    try {
        slot->bytes.resize(line * height); // a picture change may allocate
    } catch (...) {
        warnOnce(self, self.imageMemoryLogged, "picture ignored: out of memory");
        return;
    }
    const std::span<const std::uint8_t> source(static_cast<const std::uint8_t*>(pixels),
                                               (std::size_t{stride} * (height - 1)) + line);
    for (std::uint32_t y = 0; y < height; ++y) {
        const auto from = source.subspan(std::size_t{y} * stride, line);
        std::ranges::copy(from, slot->bytes.begin() + static_cast<std::ptrdiff_t>(y * line));
    }
    slot->kind = PluginImage::Kind::Rgba;
    slot->width = width;
    slot->height = height;
    self.imageSet[static_cast<std::size_t>(row)] = 1;
}

// NOLINTNEXTLINE(misc-const-correctness): the ABI fixes the signature
const char* hostPluginDir(void* ctx) noexcept
{
    return static_cast<const PluginContext*>(ctx)->plugin->dir.c_str();
}

/// Calls the plugin's sample() on the calling thread, which becomes the one allowed to push.
std::int32_t runSample(PluginContext& ctx) noexcept
{
    std::ranges::fill(ctx.pushed, std::uint8_t{0});
    for (PluginContext::TextSlot& slot : ctx.texts) {
        slot.set = false;
    }
    std::ranges::fill(ctx.imageSet, std::uint8_t{0});
    ctx.caller.store(std::this_thread::get_id());
    ctx.phase.store(Phase::Sample);
    void* instance = ctx.instance;
    const auto* descriptor = ctx.plugin->descriptor;
    const std::int32_t status = guarded([&] { return descriptor->sample(instance); });
    ctx.phase.store(Phase::Idle);
    return status;
}

/// A slow plugin's worker: one sample() per request, until `stop`.
void workerLoop(PluginContext* ctx) noexcept
{
    std::unique_lock lock(ctx->mutex);
    for (;;) {
        ctx->wake.wait(lock, [ctx] { return ctx->stop || ctx->startRequested; });
        if (ctx->stop) {
            // A round requested but never started is not running: let the destructor see
            // an idle worker (and destroy the instance) instead of a stuck sample().
            ctx->startRequested = false;
            ctx->running = false;
            ctx->wake.notify_all();
            return;
        }
        ctx->startRequested = false;
        lock.unlock();
        const std::int32_t status = runSample(*ctx);
        lock.lock();
        ctx->status = status;
        ctx->running = false;
        ctx->resultReady = true;
        ctx->wake.notify_all();
    }
}

/// Contexts of slow instances abandoned in a sample() that did not return: kept (and
/// reachable) for the life of the process, with their instance and library.
void keepForever(std::shared_ptr<PluginContext> context)
{
    // Never destroyed, not even at exit: the stuck thread may still run then, and the list's
    // destructor would destroy the contexts (and unload the libraries) under it.
    static std::mutex mutex;
    static auto* const abandoned = new std::vector<std::shared_ptr<PluginContext>>;
    const std::scoped_lock lock(mutex);
    abandoned->push_back(std::move(context));
}

} // namespace

std::unique_ptr<PluginMonitor>
PluginMonitor::create(std::shared_ptr<const PluginLoader::Loaded> plugin,
                      core::MetricRegistry& registry, std::chrono::milliseconds tick,
                      const core::PluginSettings& settings, PluginLimits limits)
{
    const PluginLoader::Loaded& p = *plugin;
    std::unique_ptr<PluginMonitor> monitor(
        new PluginMonitor(std::move(plugin), registry, tick, limits));
    PluginMonitor& m = *monitor;
    PluginContext& ctx = *m.m_context;
    m.m_options = std::make_unique<PluginOptions>(p.name, *p.descriptor, settings);
    m.m_options->setActive(true);
    ctx.phase.store(Phase::Create);
    const qk_config* config = m.m_options->config();
    const std::int32_t status =
        guarded([&] { return p.descriptor->create(&ctx.host, config, &ctx.instance); });
    ctx.phase.store(Phase::Idle);
    m.m_options->setActive(false); // the plugin may not keep reading its config
    if (status != QK_OK || ctx.instance == nullptr) {
        ctx.instance = nullptr; // failed: the plugin freed what it made, nothing to destroy
        qWarning("qkrellm: plugin '%s': create() failed", p.name.c_str());
        return nullptr;
    }
    if (ctx.rows.empty()) {
        qWarning("qkrellm: plugin '%s': declares no rows", p.name.c_str());
        return nullptr; // destroys the instance
    }
    // The host's own options: labels, charts, interval.
    const PluginOptions& options = *m.m_options;
    std::vector<std::string> keys;
    for (Row& row : ctx.rows) {
        keys.push_back(row.key);
        row.label = options.labelFor(row.key, row.label);
        row.chart = row.chart && options.chart();
        row.chartHeight = options.chartHeight();
    }
    options.checkLabels(keys);
    if (const auto seconds = options.intervalSeconds()) {
        const auto tickMs = std::max<std::int64_t>(tick.count(), 1);
        m.m_periodTicks = static_cast<int>(
            std::max<std::int64_t>(((std::int64_t{*seconds} * 1000) + (tickMs / 2)) / tickMs, 1));
    }
    ctx.staged.assign(ctx.rows.size(), kNone);
    ctx.pushed.assign(ctx.rows.size(), 0);
    ctx.texts.assign(ctx.rows.size(), {});
    ctx.stagedImages.resize(ctx.rows.size());
    ctx.images.resize(ctx.rows.size());
    ctx.imageSet.assign(ctx.rows.size(), 0);
    if (m.m_slow) {
        try {
            m.m_worker = std::thread(&workerLoop, &ctx);
        } catch (const std::system_error&) {
            qWarning("qkrellm: plugin '%s': cannot start its sampling thread", p.name.c_str());
            return nullptr; // destroys the instance (no worker)
        }
    }
    // Only now: a failed create() leaves nothing behind in the (persistent) registry.
    for (Row& row : ctx.rows) {
        if (!row.hasMetric()) {
            continue;
        }
        row.metric = registry.add({
            .id = "plugin." + p.name + '.' + row.key,
            .label = row.label,
            .unit = unitOf(row.format),
        });
    }
    return monitor;
}

PluginMonitor::PluginMonitor(std::shared_ptr<const PluginLoader::Loaded> plugin,
                             core::MetricRegistry& registry, std::chrono::milliseconds tick,
                             PluginLimits limits)
    : m_context(std::make_shared<PluginContext>())
    , m_registry(&registry)
    , m_limits(limits)
    , m_slow((plugin->descriptor->flags & QK_PLUGIN_SLOW) != 0)
{
    PluginContext& ctx = *m_context;
    ctx.plugin = std::move(plugin);
    ctx.caller.store(std::this_thread::get_id());
    ctx.host = {
        .struct_size = sizeof(qk_host_api),
        .abi_major = QK_ABI_VERSION_MAJOR,
        .abi_minor = QK_ABI_VERSION_MINOR,
        .reserved0 = 0,
        .host_ctx = &ctx,
        .log = &hostLog,
        .add_row = &hostAddRow,
        .push = &hostPush,
        .plugin_dir = &hostPluginDir,
        .config_bool = nullptr,
        .config_int = nullptr,
        .config_string = nullptr,
        .config_list_count = nullptr,
        .config_list_name = nullptr,
        .config_list_label = nullptr,
        .set_text = &hostSetText,
        .set_image_png = &hostSetImagePng,
        .set_image_rgba = &hostSetImageRgba,
    };
    PluginOptions::install(ctx.host);
    const auto tickMs = std::max<std::int64_t>(tick.count(), 1);
    const auto period = static_cast<std::int64_t>(ctx.plugin->descriptor->period_ms);
    m_periodTicks = static_cast<int>(
        std::clamp<std::int64_t>((period + (tickMs / 2)) / tickMs, 1, std::int64_t{24} * 3600));
}

PluginMonitor::~PluginMonitor()
{
    if (!m_worker.joinable()) {
        destroyInstance();
        return;
    }
    requestStop();
    PluginContext& ctx = *m_context;
    bool idle = false;
    {
        std::unique_lock lock(ctx.mutex);
        idle = ctx.wake.wait_until(lock, m_stopRequested + m_limits.stopWait,
                                   [&ctx] { return !ctx.running; });
    }
    if (idle) {
        m_worker.join();
        destroyInstance();
        return;
    }
    // The plugin is stuck in sample(): it cannot be stopped, and destroying (or unloading)
    // it under the running call would crash. Leave it running with everything it uses.
    m_worker.detach();
    qWarning("qkrellm: plugin '%s': sample() did not return in %lld ms; abandoned (not "
             "destroyed)",
             name().c_str(), static_cast<long long>(m_limits.stopWait.count()));
    keepForever(m_context);
}

void PluginMonitor::requestStop() noexcept
{
    if (!m_worker.joinable() || m_stopRequested != std::chrono::steady_clock::time_point{}) {
        return;
    }
    m_stopRequested = std::chrono::steady_clock::now();
    PluginContext& ctx = *m_context;
    const std::scoped_lock lock(ctx.mutex);
    ctx.stop = true;
    ctx.wake.notify_all();
}

void PluginMonitor::destroyInstance() noexcept
{
    PluginContext& ctx = *m_context;
    if (ctx.instance != nullptr) {
        void* instance = ctx.instance;
        const auto* descriptor = ctx.plugin->descriptor;
        guarded([&] {
            descriptor->destroy(instance);
            return std::int32_t{QK_OK};
        });
        ctx.instance = nullptr;
    }
}

void PluginMonitor::sample()
{
    if (m_slow) {
        sampleSlow();
        return;
    }
    if (m_countdown > 0) {
        --m_countdown;
        return;
    }
    m_countdown = m_periodTicks - 1;
    publish(runSample(*m_context));
}

void PluginMonitor::sampleSlow()
{
    PluginContext& ctx = *m_context;
    const auto now = std::chrono::steady_clock::now();
    bool ready = false;
    bool running = false;
    std::int32_t status = QK_OK;
    std::chrono::steady_clock::time_point started;
    {
        const std::scoped_lock lock(ctx.mutex);
        ready = ctx.resultReady;
        ctx.resultReady = false;
        running = ctx.running;
        status = ctx.status;
        started = ctx.started;
    }
    if (ready) {
        publish(status); // the worker is idle until the next request: staging is ours
    }
    if (running && !m_longWarned && now - started > m_limits.longSample) {
        m_longWarned = true;
        qWarning("qkrellm: plugin '%s': sample() still running after %lld ms", name().c_str(),
                 static_cast<long long>(
                     std::chrono::duration_cast<std::chrono::milliseconds>(now - started).count()));
    }
    if (m_countdown > 0) {
        --m_countdown;
        return;
    }
    m_countdown = m_periodTicks - 1;
    if (running || m_stopRequested != std::chrono::steady_clock::time_point{}) {
        pushNone(); // the round is skipped: no queue (or the worker was told to stop)
        return;
    }
    {
        const std::scoped_lock lock(ctx.mutex);
        ctx.startRequested = true;
        ctx.running = true;
        ctx.started = now;
    }
    m_longWarned = false;
    ctx.wake.notify_all();
}

void PluginMonitor::publish(std::int32_t status) noexcept
{
    PluginContext& ctx = *m_context;
    for (std::size_t i = 0; i < ctx.rows.size(); ++i) {
        if (ctx.rows[i].hasMetric()) {
            m_registry->push(ctx.rows[i].metric,
                             status == QK_OK && ctx.pushed[i] != 0 ? ctx.staged[i] : kNone);
        }
        PluginContext::TextSlot& slot = ctx.texts[i];
        if (slot.set) { // text is kept until set again, also through failed rounds
            slot.shown = slot.staged;
            slot.shownLength = slot.stagedLength;
        }
        if (ctx.imageSet[i] != 0) { // so is a picture; swapping moves it without a copy
            PluginImage& shown = ctx.images[i];
            PluginImage& staged = ctx.stagedImages[i];
            if (staged.kind == shown.kind && staged.width == shown.width &&
                staged.height == shown.height && staged.bytes == shown.bytes) {
                continue; // the same picture again: nothing to decode
            }
            shown.bytes.swap(staged.bytes);
            shown.kind = staged.kind;
            shown.width = staged.width;
            shown.height = staged.height;
            ++shown.generation;
        }
    }
    if (status == QK_OK) {
        m_errors = 0;
    } else if (++m_errors == kErrorsBeforeWarning) {
        qWarning("qkrellm: plugin '%s': sample() failed %d times in a row", name().c_str(),
                 kErrorsBeforeWarning);
    }
}

void PluginMonitor::pushNone() noexcept
{
    for (const Row& row : m_context->rows) {
        if (row.hasMetric()) {
            m_registry->push(row.metric, kNone);
        }
    }
}

std::u16string_view PluginMonitor::text(std::size_t row) const
{
    const PluginContext::TextSlot& slot = m_context->texts.at(row);
    return {slot.shown.data(), slot.shownLength};
}

const PluginImage& PluginMonitor::image(std::size_t row) const
{
    return m_context->images.at(row);
}

bool PluginMonitor::sampling() const
{
    const std::scoped_lock lock(m_context->mutex);
    return m_context->running;
}

bool PluginMonitor::insideSample() const
{
    return m_context->phase.load() == Phase::Sample;
}

bool PluginMonitor::waitIdle(std::chrono::milliseconds timeout)
{
    PluginContext& ctx = *m_context;
    std::unique_lock lock(ctx.mutex);
    return ctx.wake.wait_for(lock, timeout, [&ctx] { return !ctx.running; });
}

} // namespace qk::pluginhost
