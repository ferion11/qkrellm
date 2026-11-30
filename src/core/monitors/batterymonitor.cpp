// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/monitors/batterymonitor.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <optional>
#include <span>

#include <dirent.h>

namespace qk::core {

namespace {

constexpr std::size_t kUeventCapacity = 4096;
constexpr std::size_t kAttributeCapacity = 64;

std::vector<std::string> supplyDirs(const std::string& root)
{
    std::vector<std::string> names;
    const std::unique_ptr<DIR, int (*)(DIR*)> dir(::opendir(root.c_str()), ::closedir);
    if (!dir) {
        return names;
    }
    // Startup-only and single-threaded: readdir's static state is not shared.
    while (const dirent* entry = ::readdir(dir.get())) { // NOLINT(concurrency-mt-unsafe)
        const std::string_view name(entry->d_name);
        if (!name.starts_with('.')) {
            names.emplace_back(name);
        }
    }
    std::ranges::sort(names); // stable order (BAT0 before BAT1)
    return names;
}

std::optional<std::string> readSmall(const std::string& path)
{
    sensors::ProcFile file(path.c_str(), kAttributeCapacity, sensors::ProcFile::Mode::Attribute);
    if (const auto text = file.read()) {
        return std::string(*text);
    }
    return std::nullopt;
}

struct Kind
{
    sensors::PowerSupply::Type type = sensors::PowerSupply::Type::Unknown;
    bool deviceScope = false;
};

/// Type and scope of a supply without querying the hardware. The "type" attribute is static
/// in the kernel; "uevent" makes the driver read every property (an ACPI battery query, which
/// can take tens of ms on some embedded controllers), so it is only the fallback for trees
/// without "type" (the test fixtures keep only uevent).
Kind classify(const std::string& dir)
{
    if (const auto type = readSmall(dir + "/type")) {
        Kind kind{.type = sensors::parsePowerSupplyType(*type)};
        if (const auto scope = readSmall(dir + "/scope")) {
            kind.deviceScope = scope->starts_with("Device");
        }
        return kind;
    }
    if (const auto uevent = readSmall(dir + "/uevent")) {
        const auto supply = sensors::parsePowerSupplyUevent(*uevent);
        return {.type = supply.type, .deviceScope = supply.deviceScope};
    }
    return {};
}

} // namespace

BatteryMonitor::BatteryMonitor(MetricRegistry& registry, const std::string& root)
    : m_registry(&registry)
    , m_charge(registry.add({.id = "battery.charge", .label = "Bat", .unit = MetricUnit::Fraction}))
    , m_seconds(
          registry.add({.id = "battery.seconds", .label = "Bat time", .unit = MetricUnit::Count}))
    , m_state(
          registry.add({.id = "battery.state", .label = "Bat state", .unit = MetricUnit::Count}))
    , m_ac(registry.add({.id = "power.ac", .label = "AC", .unit = MetricUnit::Count}))
{
    for (const std::string& name : supplyDirs(root)) {
        if (m_files.size() == kMaxSupplies) {
            break;
        }
        std::string dir = root;
        dir += '/';
        dir += name;
        const auto kind = classify(dir);
        using Type = sensors::PowerSupply::Type;
        const bool battery = kind.type == Type::Battery && !kind.deviceScope;
        if (battery || kind.type == Type::Mains || kind.type == Type::Usb) {
            sensors::ProcFile file((dir + "/uevent").c_str(), kUeventCapacity,
                                   sensors::ProcFile::Mode::Attribute);
            if (file.isOpen()) {
                m_hasBattery = m_hasBattery || battery;
                m_files.push_back(std::move(file));
            }
        }
    }
}

void BatteryMonitor::sample()
{
    read();
    m_read = true;
}

void BatteryMonitor::read()
{
    std::size_t count = 0;
    for (sensors::ProcFile& file : m_files) {
        if (const auto text = file.read()) {
            m_parsed.at(count++) = sensors::parsePowerSupplyUevent(*text);
        }
    }
    const auto e = sensors::estimateBattery(std::span(m_parsed.data(), count));
    m_registry->push(m_ac, e.acOnline ? 1.0F : 0.0F);
    if (!e.hasBattery) {
        return;
    }
    m_registry->push(m_charge, e.fraction ? static_cast<float>(*e.fraction)
                                          : std::numeric_limits<float>::quiet_NaN());
    m_registry->push(m_seconds, e.secondsLeft ? static_cast<float>(*e.secondsLeft)
                                              : std::numeric_limits<float>::quiet_NaN());
    m_registry->push(m_state, static_cast<float>(static_cast<int>(e.state)));
}

} // namespace qk::core
