// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/monitors/hwmonmonitor.h"

#include "sensors/sysfsvalue.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace qk::core {

namespace {

using sensors::HwmonSensor;

constexpr std::size_t kValueCapacity = 64; // "-123456\n"
constexpr double kMilli = 1000.0;

bool isCpuTemperature(const HwmonSensor& s)
{
    if (s.kind != HwmonSensor::Kind::Temperature) {
        return false;
    }
    if (s.chip == "coretemp") {
        return s.label.starts_with("Package id");
    }
    if (s.chip == "k10temp" || s.chip == "zenpower") {
        return s.label == "Tctl" || s.label == "Tdie";
    }
    return s.chip == "cpu_thermal"; // Raspberry Pi and other SoCs
}

/// "<chip>.<device or hwmonN>.<temp|fan><channel>".
std::string idOf(const HwmonSensor& s)
{
    const std::string where = s.device.empty() ? "hwmon" + std::to_string(s.hwmon) : s.device;
    const bool temp = s.kind == HwmonSensor::Kind::Temperature;
    return s.chip + "." + where + "." + (temp ? "temp" : "fan") + std::to_string(s.channel);
}

struct ParsedId
{
    std::string_view chip;
    bool temperature = true;
};

/// "<chip>.<device>.<temp|fan><N>"; the device may itself contain dots ("coretemp.0").
std::optional<ParsedId> parseId(std::string_view id)
{
    const auto first = id.find('.');
    const auto last = id.rfind('.');
    if (first == std::string_view::npos || first == 0 || last <= first + 1) {
        return std::nullopt;
    }
    const std::string_view input = id.substr(last + 1);
    const bool temp = input.starts_with("temp");
    const std::string_view channel = input.substr(temp ? 4 : 3);
    if ((!temp && !input.starts_with("fan")) || channel.empty() ||
        !std::ranges::all_of(channel, [](char c) { return c >= '0' && c <= '9'; })) {
        return std::nullopt;
    }
    return ParsedId{.chip = id.substr(0, first), .temperature = temp};
}

} // namespace

HwmonMonitor::HwmonMonitor(MetricRegistry& registry, const std::string& root,
                           std::chrono::microseconds slowThreshold)
    : m_registry(&registry)
    , m_root(root)
    , m_sensors(sensors::discoverHwmon(root))
    , m_slowThreshold(slowThreshold)
{
    m_active.reserve(m_sensors.size()); // enable() never reallocates under the sampler
}

std::optional<MetricHandle> HwmonMonitor::enable(std::size_t index)
{
    if (index >= m_sensors.size()) {
        return std::nullopt;
    }
    for (const Active& a : m_active) {
        if (a.index == index) {
            return a.handle;
        }
    }
    const HwmonSensor& s = m_sensors[index];
    const bool temp = s.kind == HwmonSensor::Kind::Temperature;
    const MetricHandle handle = m_registry->add({
        .id = "hwmon." + sensorId(index),
        .label = displayName(index) + " " + s.label,
        .unit = temp ? MetricUnit::Celsius : MetricUnit::Rpm,
    });
    m_active.push_back({
        .index = index,
        .temperature = temp,
        .handle = handle,
        .file = sensors::ProcFile(s.inputPath.c_str(), kValueCapacity,
                                  sensors::ProcFile::Mode::Attribute),
        .phase = m_active.size(), // spreads slow sensors over different ticks
    });
    return handle;
}

std::string HwmonMonitor::sensorId(std::size_t index) const
{
    return idOf(m_sensors.at(index));
}

std::optional<std::size_t> HwmonMonitor::indexOfId(std::string_view id) const
{
    for (std::size_t i = 0; i < m_sensors.size(); ++i) {
        if (sensorId(i) == id) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<MetricHandle> HwmonMonitor::enableId(std::string_view id)
{
    const auto parsed = parseId(id);
    if (!parsed) {
        return std::nullopt;
    }
    if (const auto index = indexOfId(id)) {
        return enable(*index);
    }
    for (const Active& a : m_active) {
        if (a.index == kUnresolved && a.missingId == id) {
            return a.handle;
        }
    }
    const MetricHandle handle = m_registry->add({
        .id = "hwmon." + std::string(id),
        .label = std::string(parsed->chip),
        .unit = parsed->temperature ? MetricUnit::Celsius : MetricUnit::Rpm,
    });
    m_active.push_back({
        .index = kUnresolved,
        .temperature = parsed->temperature,
        .missingId = std::string(id),
        .handle = handle,
        .file = sensors::ProcFile("", kValueCapacity, sensors::ProcFile::Mode::Attribute),
        .phase = m_active.size(),
    });
    ++m_missing;
    return handle;
}

std::string HwmonMonitor::rowLabel(std::size_t index, bool chipShared) const
{
    const HwmonSensor& s = m_sensors.at(index);
    if (s.kind == HwmonSensor::Kind::Fan || chipShared) {
        return s.label;
    }
    return displayName(index);
}

void HwmonMonitor::resolveMissing()
{
    std::vector<HwmonSensor> found = sensors::discoverHwmon(m_root);
    for (Active& a : m_active) {
        if (a.index != kUnresolved) {
            continue;
        }
        for (HwmonSensor& s : found) {
            if (idOf(s) != a.missingId) {
                continue;
            }
            // Appended: indexes of sensors already in use stay valid.
            a.file = sensors::ProcFile(s.inputPath.c_str(), kValueCapacity,
                                       sensors::ProcFile::Mode::Attribute);
            m_sensors.push_back(std::move(s));
            a.index = m_sensors.size() - 1;
            a.missingId.clear();
            --m_missing;
            break;
        }
    }
}

void HwmonMonitor::sample()
{
    if (m_missing > 0 && m_tick % kRetryTicks == 0) {
        resolveMissing();
    }
    for (Active& a : m_active) {
        if (a.index == kUnresolved) {
            continue;
        }
        if ((m_tick + a.phase) % static_cast<std::uint64_t>(a.period) == 0) {
            readTimed(a);
        }
    }
    ++m_tick;
}

void HwmonMonitor::readTimed(Active& a)
{
    const auto start = std::chrono::steady_clock::now();
    read(a);
    a.recent.at(a.reads % kTimedReads) = std::chrono::steady_clock::now() - start;
    ++a.reads;
    if (a.reads < kTimedReads) {
        return;
    }
    const auto fastest = std::ranges::min(a.recent);
    if (fastest > kVerySlowFactor * m_slowThreshold) {
        a.period = kVerySlowPeriodTicks;
    } else {
        a.period = fastest > m_slowThreshold ? kSlowPeriodTicks : 1;
    }
}

int HwmonMonitor::periodTicksOf(std::size_t index) const
{
    for (const Active& a : m_active) {
        if (a.index == index) {
            return a.period;
        }
    }
    return 0;
}

void HwmonMonitor::read(Active& active)
{
    const auto text = active.file.read();
    if (!text) {
        return; // sensor gone or busy: no new point
    }
    const auto raw = sensors::parseSysfsInteger(*text);
    if (!raw) {
        return;
    }
    const double value =
        active.temperature ? static_cast<double>(*raw) / kMilli : static_cast<double>(*raw);
    m_registry->push(active.handle, static_cast<float>(value));
}

std::string HwmonMonitor::displayName(std::size_t index) const
{
    const HwmonSensor& s = m_sensors.at(index);
    const bool shared = std::ranges::any_of(
        m_sensors, [&](const HwmonSensor& o) { return o.chip == s.chip && o.hwmon != s.hwmon; });
    return shared && !s.device.empty() ? s.device : s.chip;
}

std::optional<std::size_t> HwmonMonitor::cpuTemperature() const
{
    for (std::size_t i = 0; i < m_sensors.size(); ++i) {
        if (isCpuTemperature(m_sensors[i])) {
            return i;
        }
    }
    return std::nullopt;
}

std::vector<std::size_t> HwmonMonitor::defaultSelection() const
{
    std::vector<std::size_t> selection;
    const auto cpu = cpuTemperature();
    if (cpu) {
        selection.push_back(*cpu);
    }
    for (std::size_t i = 0; i < m_sensors.size(); ++i) {
        const HwmonSensor& s = m_sensors[i];
        if (s.kind != HwmonSensor::Kind::Temperature || (cpu && s.hwmon == m_sensors[*cpu].hwmon)) {
            continue;
        }
        const bool firstOfChip = std::ranges::none_of(
            selection, [&](std::size_t j) { return m_sensors[j].hwmon == s.hwmon; });
        if (firstOfChip) {
            selection.push_back(i);
        }
    }
    for (std::size_t i = 0; i < m_sensors.size(); ++i) {
        if (m_sensors[i].kind == HwmonSensor::Kind::Fan) {
            selection.push_back(i);
        }
    }
    return selection;
}

} // namespace qk::core
