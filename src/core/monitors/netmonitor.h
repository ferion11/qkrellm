// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/metricregistry.h"
#include "core/monitor.h"
#include "sensors/netdev.h"
#include "sensors/procfile.h"

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace qk::core {

/// Network throughput. Interfaces are chosen once, at construction: every interface except
/// "lo" that is backed by a device (`<sysClassNet>/<name>/device` exists, i.e. not a
/// bridge, veth, tun or other virtual one); if there is none, every interface except "lo".
/// For each it registers "net.<name>.rx", "net.<name>.tx" and "net.<name>.total" in bytes
/// per second (MetricUnit::BytesPerSecond).
/// Counters come from /proc/net/dev, which the kernel formats for every interface of the
/// host, or from `<sysClassNet>/<name>/statistics/{rx,tx}_bytes`, which cost about twice
/// as much per interface (each file queries the driver) but only for the shown ones. The
/// sysfs files are used when the host has more than kSysfsRatio × as many interfaces as
/// are shown (containers, bridges: tens or hundreds of veths), or more than /proc/net/dev
/// parsing keeps (sensors::NetDev::kMaxInterfaces).
/// Interfaces that appear later are not added; one that disappears reads 0 until it is back.
class NetMonitor final : public Monitor
{
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::size_t kSysfsRatio = 2;

    /// `interfaces` non-empty: exactly these, in this order (configured selection); one not
    /// seen yet pushes nothing (shown as "--"). Empty: the automatic choice described above.
    explicit NetMonitor(MetricRegistry& registry, const std::vector<std::string>& interfaces = {},
                        const char* path = "/proc/net/dev",
                        const char* sysClassNet = "/sys/class/net");
    ~NetMonitor() override;
    NetMonitor(const NetMonitor&) = delete;
    NetMonitor& operator=(const NetMonitor&) = delete;
    NetMonitor(NetMonitor&&) = delete;
    NetMonitor& operator=(NetMonitor&&) = delete;

    void sample() override;
    /// Same as sample() with an explicit timestamp (tests).
    void sampleAt(Clock::time_point now);

    struct Interface
    {
        std::string name;
        MetricHandle rx = 0;
        MetricHandle tx = 0;
        MetricHandle total = 0;
    };

    [[nodiscard]] bool isValid() const { return m_valid; }
    [[nodiscard]] const std::vector<Interface>& interfaces() const { return m_interfaces; }
    /// Counters are read from sysfs statistics files rather than /proc/net/dev.
    [[nodiscard]] bool readsSysfs() const { return !m_sysfs.empty(); }

private:
    struct Counters
    {
        std::uint64_t rx = 0;
        std::uint64_t tx = 0;
        bool present = false; ///< rx/tx hold a baseline
        bool seen = false;    ///< the interface existed at some point (else nothing is pushed)
    };

    struct SysfsCounters
    {
        std::string rxPath;
        std::string txPath;
        sensors::ProcFile rx;
        sensors::ProcFile tx;
    };

    bool readInto(sensors::NetDev& out);
    void openSysfs(const char* sysClassNet);
    std::optional<Counters> readSysfs(SysfsCounters& files);

    MetricRegistry* m_registry;
    sensors::ProcFile m_file;
    std::unique_ptr<sensors::NetDev> m_current; // ~3 KiB, allocated once
    std::vector<Interface> m_interfaces;
    std::vector<Counters> m_previous;   // parallel to m_interfaces
    std::vector<SysfsCounters> m_sysfs; // parallel to m_interfaces, or empty
    Clock::time_point m_previousTime;
    bool m_valid = false;
};

} // namespace qk::core
