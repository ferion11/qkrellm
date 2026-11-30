// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/monitors/netmonitor.h"

#include "sensors/rate.h"
#include "sensors/sysfsvalue.h"

#include <algorithm>

#include <dirent.h>
#include <sys/stat.h>

namespace qk::core {

namespace {

constexpr std::size_t kCounterCapacity = 32; // "18446744073709551615\n"

std::string join(const char* sysClassNet, std::string_view name, const char* leaf)
{
    std::string path(sysClassNet);
    path += '/';
    path += name;
    path += leaf;
    return path;
}

bool hasDevice(const char* sysClassNet, std::string_view name)
{
    struct stat st{};
    return ::stat(join(sysClassNet, name, "/device").c_str(), &st) == 0;
}

/// Interface names in `sysClassNet`, sorted. Startup only.
std::vector<std::string> listInterfaces(const char* sysClassNet)
{
    std::vector<std::string> names;
    const std::unique_ptr<DIR, int (*)(DIR*)> dir(::opendir(sysClassNet), ::closedir);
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
    std::ranges::sort(names);
    return names;
}

std::optional<std::uint64_t> readCounter(sensors::ProcFile& file)
{
    const auto text = file.read();
    if (!text) {
        return std::nullopt;
    }
    const auto value = sensors::parseSysfsInteger(*text);
    if (!value || *value < 0) {
        return std::nullopt;
    }
    return static_cast<std::uint64_t>(*value);
}

} // namespace

NetMonitor::NetMonitor(MetricRegistry& registry, const std::vector<std::string>& interfaces,
                       const char* path, const char* sysClassNet)
    : m_registry(&registry)
    , m_file(path, std::size_t{4} * 1024)
    , m_current(std::make_unique<sensors::NetDev>())
    , m_previousTime(Clock::now())
{
    if (!readInto(*m_current)) {
        return;
    }
    m_valid = true;
    const sensors::NetDev& dev = *m_current;

    // /proc/net/dev order (ifindex), then any interface it had no room for.
    std::vector<std::string> names;
    names.reserve(dev.count);
    for (std::size_t i = 0; i < dev.count; ++i) {
        names.emplace_back(dev.interfaces.at(i).name());
    }
    const bool truncated = dev.count == sensors::NetDev::kMaxInterfaces;
    if (truncated) {
        for (std::string& name : listInterfaces(sysClassNet)) {
            if (std::ranges::find(names, name) == names.end()) {
                names.push_back(std::move(name));
            }
        }
    }

    std::vector<std::string_view> chosen;
    const bool configured = !interfaces.empty();
    for (const std::string& name : configured ? interfaces : names) {
        if (configured || (name != "lo" && hasDevice(sysClassNet, name))) {
            chosen.emplace_back(name);
        }
    }
    if (chosen.empty()) {
        for (const std::string& name : names) {
            if (name != "lo") {
                chosen.emplace_back(name);
            }
        }
    }

    for (const std::string_view view : chosen) {
        const std::string name(view);
        const auto add = [&](const char* suffix, const std::string& label) {
            return registry.add({
                .id = "net." + name + "." + suffix,
                .label = label,
                .unit = MetricUnit::BytesPerSecond,
            });
        };
        m_interfaces.push_back({
            .name = name,
            .rx = add("rx", name + " rx"),
            .tx = add("tx", name + " tx"),
            .total = add("total", name),
        });
        Counters baseline{.seen = !configured}; // automatic choices exist by construction
        if (const auto i = dev.find(name)) {
            const sensors::NetInterface& itf = dev.interfaces.at(*i);
            baseline = {.rx = itf.rxBytes, .tx = itf.txBytes, .present = true, .seen = true};
        }
        m_previous.push_back(baseline);
    }

    if (!m_interfaces.empty() && (truncated || names.size() > kSysfsRatio * m_interfaces.size())) {
        openSysfs(sysClassNet);
    }
}

NetMonitor::~NetMonitor() = default;

void NetMonitor::openSysfs(const char* sysClassNet)
{
    for (const Interface& itf : m_interfaces) {
        std::string rx = join(sysClassNet, itf.name, "/statistics/rx_bytes");
        std::string tx = join(sysClassNet, itf.name, "/statistics/tx_bytes");
        sensors::ProcFile rxFile(rx.c_str(), kCounterCapacity, sensors::ProcFile::Mode::Attribute);
        sensors::ProcFile txFile(tx.c_str(), kCounterCapacity, sensors::ProcFile::Mode::Attribute);
        if (!rxFile.isOpen() || !txFile.isOpen()) {
            m_sysfs.clear(); // no statistics files: stay with /proc/net/dev
            return;
        }
        m_sysfs.push_back({
            .rxPath = std::move(rx),
            .txPath = std::move(tx),
            .rx = std::move(rxFile),
            .tx = std::move(txFile),
        });
    }
    for (std::size_t k = 0; k < m_sysfs.size(); ++k) {
        const auto counters = readSysfs(m_sysfs[k]);
        const bool seen = m_previous[k].seen;
        m_previous[k] = counters.value_or(Counters{});
        m_previous[k].seen = seen || counters.has_value();
    }
}

std::optional<NetMonitor::Counters> NetMonitor::readSysfs(SysfsCounters& files)
{
    const auto rx = readCounter(files.rx);
    const auto tx = readCounter(files.tx);
    if (rx && tx) {
        return Counters{.rx = *rx, .tx = *tx, .present = true};
    }
    // The interface went away (reads fail with ENODEV) and may come back as a new object:
    // reopen by path, so the next tick reads it if it is there again.
    files.rx.reopen(files.rxPath.c_str());
    files.tx.reopen(files.txPath.c_str());
    return std::nullopt;
}

bool NetMonitor::readInto(sensors::NetDev& out)
{
    const auto text = m_file.read();
    if (!text) {
        return false;
    }
    auto parsed = sensors::parseNetDev(*text);
    if (!parsed) {
        return false;
    }
    out = *parsed;
    return true;
}

void NetMonitor::sample()
{
    sampleAt(Clock::now());
}

void NetMonitor::sampleAt(Clock::time_point now)
{
    if (!m_valid || (m_sysfs.empty() && !readInto(*m_current))) {
        return; // charts simply get no new point
    }
    const double seconds = std::chrono::duration<double>(now - m_previousTime).count();
    m_previousTime = now;

    for (std::size_t k = 0; k < m_interfaces.size(); ++k) {
        const Interface& itf = m_interfaces[k];
        std::optional<Counters> current;
        if (!m_sysfs.empty()) {
            current = readSysfs(m_sysfs[k]);
        } else if (const auto index = m_current->find(itf.name)) {
            const sensors::NetInterface& c = m_current->interfaces.at(*index);
            current = Counters{.rx = c.rxBytes, .tx = c.txBytes, .present = true};
        }
        Counters& previous = m_previous[k];
        double rx = 0.0;
        double tx = 0.0;
        if (current) {
            if (previous.present) {
                rx = sensors::counterRate(previous.rx, current->rx, seconds);
                tx = sensors::counterRate(previous.tx, current->tx, seconds);
            }
            previous = *current;
            previous.seen = true;
        } else if (previous.seen) {
            previous.present = false; // gone: 0 now, a new baseline when it is back
        } else {
            continue; // configured but never seen: no point at all ("--")
        }
        m_registry->push(itf.rx, static_cast<float>(rx));
        m_registry->push(itf.tx, static_cast<float>(tx));
        m_registry->push(itf.total, static_cast<float>(rx + tx));
    }
}

} // namespace qk::core
