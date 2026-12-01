// SPDX-License-Identifier: GPL-3.0-or-later
#include "pluginhost/pluginmonitor.h"

#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>

namespace qk::pluginhost {

namespace {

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

} // namespace

std::unique_ptr<PluginMonitor>
PluginMonitor::create(std::shared_ptr<const PluginLoader::Loaded> plugin,
                      core::MetricRegistry& registry, std::chrono::milliseconds tick)
{
    const PluginLoader::Loaded& p = *plugin;
    std::unique_ptr<PluginMonitor> monitor(new PluginMonitor(std::move(plugin), registry, tick));
    monitor->m_phase = Phase::Create;
    const qk_status status = p.descriptor->create(&monitor->m_host, nullptr, &monitor->m_instance);
    monitor->m_phase = Phase::Idle;
    if (status != QK_OK || monitor->m_instance == nullptr) {
        monitor->m_instance = nullptr; // nothing to destroy
        qWarning("qkrellm: plugin '%s': create() failed", p.name.c_str());
        return nullptr;
    }
    if (monitor->m_rows.empty()) {
        qWarning("qkrellm: plugin '%s': declares no rows", p.name.c_str());
        return nullptr;
    }
    return monitor;
}

PluginMonitor::PluginMonitor(std::shared_ptr<const PluginLoader::Loaded> plugin,
                             core::MetricRegistry& registry, std::chrono::milliseconds tick)
    : m_plugin(std::move(plugin))
    , m_registry(&registry)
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
    };
    const auto tickMs = std::max<std::int64_t>(tick.count(), 1);
    const auto period = static_cast<std::int64_t>(m_plugin->descriptor->period_ms);
    m_periodTicks = static_cast<int>(
        std::clamp<std::int64_t>((period + (tickMs / 2)) / tickMs, 1, std::int64_t{24} * 3600));
}

PluginMonitor::~PluginMonitor()
{
    if (m_instance != nullptr) {
        m_plugin->descriptor->destroy(m_instance);
    }
}

void PluginMonitor::sample()
{
    for (Row& row : m_rows) {
        row.pushed = false;
    }
    m_phase = Phase::Sample;
    const qk_status status = m_plugin->descriptor->sample(m_instance);
    m_phase = Phase::Idle;
    constexpr float kNone = std::numeric_limits<float>::quiet_NaN();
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

void PluginMonitor::hostLog(void* ctx, qk_log_level level, const char* message) noexcept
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
    const bool valid = self->m_phase == Phase::Create && row != nullptr &&
                       row->struct_size >= sizeof(qk_row_desc) && row->label != nullptr &&
                       !std::string_view(row->label).empty() && std::isfinite(row->chart_max) &&
                       row->chart_max >= 0.0 && self->m_rows.size() < kMaxRows;
    if (!valid) {
        qWarning("qkrellm: plugin '%s': add_row() rejected (outside create() or invalid)",
                 self->name().c_str());
        return -1;
    }
    try {
        std::uint32_t format = row->format;
        if (!knownFormat(format)) {
            qWarning("qkrellm: plugin '%s': unknown format %u; shown as a number",
                     self->name().c_str(), format);
            format = QK_FORMAT_NUMBER;
        }
        const auto index = static_cast<std::int32_t>(self->m_rows.size());
        Row r{
            .label = row->label,
            .format = format,
            .chart = (row->flags & QK_ROW_CHART) != 0,
            .chartMax = row->chart_max,
            .metric = self->m_registry->add({
                .id = "plugin." + self->name() + '.' + std::to_string(index),
                .label = row->label,
                .unit = unitOf(format),
            }),
        };
        self->m_rows.push_back(std::move(r));
        return index;
    } catch (...) {
        return -1;
    }
}

void PluginMonitor::hostPush(void* ctx, std::int32_t row, double value) noexcept
{
    auto* self = static_cast<PluginMonitor*>(ctx);
    if (self->m_phase != Phase::Sample || row < 0 ||
        static_cast<std::size_t>(row) >= self->m_rows.size()) {
        if (!self->m_misuseLogged) {
            self->m_misuseLogged = true;
            qWarning("qkrellm: plugin '%s': push() outside sample() or to an unknown row "
                     "ignored",
                     self->name().c_str());
        }
        return;
    }
    Row& r = self->m_rows[static_cast<std::size_t>(row)];
    if (r.pushed) {
        return; // one value per row and round: the first wins
    }
    r.pushed = true;
    self->m_registry->push(r.metric, static_cast<float>(value));
}

const char* PluginMonitor::hostPluginDir(void* ctx) noexcept
{
    return static_cast<const PluginMonitor*>(ctx)->m_plugin->dir.c_str();
}

} // namespace qk::pluginhost
