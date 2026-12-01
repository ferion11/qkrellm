// SPDX-License-Identifier: GPL-3.0-or-later
#include "pluginhost/pluginmonitor.h"

#include "core/config.h"

#include <QtGlobal>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <limits>
#include <string_view>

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
    return format <= QK_FORMAT_DBM;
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

} // namespace

std::unique_ptr<PluginMonitor>
PluginMonitor::create(std::shared_ptr<const PluginLoader::Loaded> plugin,
                      core::MetricRegistry& registry, std::chrono::milliseconds tick,
                      const core::PluginSettings& settings)
{
    const PluginLoader::Loaded& p = *plugin;
    std::unique_ptr<PluginMonitor> monitor(new PluginMonitor(std::move(plugin), registry, tick));
    PluginMonitor& m = *monitor;
    m.m_options = std::make_unique<PluginOptions>(p.name, *p.descriptor, settings);
    m.m_options->setActive(true);
    m.m_phase = Phase::Create;
    const qk_config* config = m.m_options->config();
    const std::int32_t status =
        guarded([&] { return p.descriptor->create(&m.m_host, config, &m.m_instance); });
    m.m_phase = Phase::Idle;
    m.m_options->setActive(false); // the plugin may not keep reading its config
    if (status != QK_OK || m.m_instance == nullptr) {
        m.m_instance = nullptr; // failed: the plugin freed what it made, nothing to destroy
        qWarning("qkrellm: plugin '%s': create() failed", p.name.c_str());
        return nullptr;
    }
    if (m.m_rows.empty()) {
        qWarning("qkrellm: plugin '%s': declares no rows", p.name.c_str());
        return nullptr; // destroys the instance
    }
    // The host's own options: labels, charts, interval.
    const PluginOptions& options = *m.m_options;
    std::vector<std::string> keys;
    for (Row& row : m.m_rows) {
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
    // Only now: a failed create() leaves nothing behind in the (persistent) registry.
    for (Row& row : m.m_rows) {
        row.metric = registry.add({
            .id = "plugin." + p.name + '.' + row.key,
            .label = row.label,
            .unit = unitOf(row.format),
        });
    }
    return monitor;
}

PluginMonitor::PluginMonitor(std::shared_ptr<const PluginLoader::Loaded> plugin,
                             core::MetricRegistry& registry, std::chrono::milliseconds tick)
    : m_plugin(std::move(plugin))
    , m_registry(&registry)
    , m_thread(std::this_thread::get_id())
{
    m_host = {
        .struct_size = sizeof(qk_host_api),
        .abi_major = QK_ABI_VERSION_MAJOR,
        .abi_minor = QK_ABI_VERSION_MINOR,
        .reserved0 = 0,
        .host_ctx = this,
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
    };
    PluginOptions::install(m_host);
    const auto tickMs = std::max<std::int64_t>(tick.count(), 1);
    const auto period = static_cast<std::int64_t>(m_plugin->descriptor->period_ms);
    m_periodTicks = static_cast<int>(
        std::clamp<std::int64_t>((period + (tickMs / 2)) / tickMs, 1, std::int64_t{24} * 3600));
}

PluginMonitor::~PluginMonitor()
{
    if (m_instance != nullptr) {
        void* instance = m_instance;
        const auto* descriptor = m_plugin->descriptor;
        guarded([&] {
            descriptor->destroy(instance);
            return std::int32_t{QK_OK};
        });
    }
}

void PluginMonitor::sample()
{
    for (Row& row : m_rows) {
        row.pushed = false;
    }
    m_phase = Phase::Sample;
    void* instance = m_instance;
    const auto* descriptor = m_plugin->descriptor;
    const std::int32_t status = guarded([&] { return descriptor->sample(instance); });
    m_phase = Phase::Idle;
    for (const Row& row : m_rows) {
        if (status != QK_OK || !row.pushed) {
            m_registry->push(row.metric, kNone);
        }
    }
    if (status == QK_OK) {
        m_errors = 0;
    } else if (++m_errors == kErrorsBeforeWarning) {
        qWarning("qkrellm: plugin '%s': sample() failed %d times in a row", name().c_str(),
                 kErrorsBeforeWarning);
    }
}

bool PluginMonitor::allowed(Phase phase, bool& flag, const char* what) noexcept
{
    const bool ok = m_phase == phase && std::this_thread::get_id() == m_thread;
    if (!ok && !flag) {
        flag = true;
        qWarning("qkrellm: plugin '%s': %s ignored (only from the thread inside %s)",
                 name().c_str(), what, phase == Phase::Create ? "create()" : "sample()");
    }
    return ok;
}

void PluginMonitor::hostLog(void* ctx, std::uint32_t level, const char* message) noexcept
{
    const auto* self = static_cast<const PluginMonitor*>(ctx);
    const char* text = message != nullptr ? message : "";
    const char* name = self->name().c_str();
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

std::int32_t PluginMonitor::hostAddRow(void* ctx, const qk_row_desc* row) noexcept
{
    auto* self = static_cast<PluginMonitor*>(ctx);
    if (!self->allowed(Phase::Create, self->m_addRowMisuseLogged, "add_row()")) {
        return -1;
    }
    const char* problem = nullptr;
    if (row == nullptr || row->struct_size < sizeof(qk_row_desc)) {
        problem = "missing or too small";
    } else if (row->reserved0 != 0 || (row->flags & ~QK_ROW_CHART) != 0) {
        problem = "reserved0 or unknown flags set";
    } else if (row->label == nullptr || std::string_view(row->label).empty()) {
        problem = "no label";
    } else if (row->key == nullptr || !core::isValidPluginName(row->key)) {
        problem = "key missing or not [a-z0-9-]+";
    } else if (std::ranges::any_of(self->m_rows, [&](const Row& r) { return r.key == row->key; })) {
        problem = "key repeated";
    } else if (!std::isfinite(row->chart_max) || row->chart_max < 0.0) {
        problem = "chart_max negative or not finite";
    } else if (self->m_rows.size() >= kMaxRows) {
        problem = "too many rows";
    }
    if (problem != nullptr) {
        qWarning("qkrellm: plugin '%s': add_row() rejected: %s", self->name().c_str(), problem);
        return -1;
    }
    try {
        std::uint32_t format = row->format;
        if (!knownFormat(format)) {
            qWarning("qkrellm: plugin '%s': unknown format %u; shown as a number",
                     self->name().c_str(), format);
            format = QK_FORMAT_NUMBER;
        }
        self->m_rows.push_back({
            .key = row->key,
            .label = row->label,
            .format = format,
            .chart = (row->flags & QK_ROW_CHART) != 0,
            .chartMax = row->chart_max,
        });
        return static_cast<std::int32_t>(self->m_rows.size() - 1);
    } catch (...) {
        return -1;
    }
}

void PluginMonitor::hostPush(void* ctx, std::int32_t row, double value) noexcept
{
    auto* self = static_cast<PluginMonitor*>(ctx);
    if (!self->allowed(Phase::Sample, self->m_pushMisuseLogged, "push()")) {
        return;
    }
    if (row < 0 || static_cast<std::size_t>(row) >= self->m_rows.size()) {
        if (!self->m_pushMisuseLogged) {
            self->m_pushMisuseLogged = true;
            qWarning("qkrellm: plugin '%s': push() to an unknown row ignored",
                     self->name().c_str());
        }
        return;
    }
    Row& r = self->m_rows[static_cast<std::size_t>(row)];
    if (r.pushed) {
        return; // one value per row and round: the first wins
    }
    r.pushed = true;
    // Float storage: out-of-range values are clamped (the cast would be undefined),
    // infinities and NaN mean "no value".
    const float stored =
        std::isfinite(value)
            ? static_cast<float>(std::clamp(value, -double{FLT_MAX}, double{FLT_MAX}))
            : kNone;
    self->m_registry->push(r.metric, stored);
}

const char* PluginMonitor::hostPluginDir(void* ctx) noexcept
{
    return static_cast<const PluginMonitor*>(ctx)->m_plugin->dir.c_str();
}

} // namespace qk::pluginhost
