// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <vector>

namespace qk::core {

/// What the preferences can offer for selection: every hwmon input, every mounted filesystem
/// that holds files (pseudo filesystems such as proc, sysfs or cgroup left out; tmpfs kept),
/// every network interface but "lo", and the wireless ones among them. Built on demand when the
/// preferences open (allocates).
struct DeviceCatalog
{
    struct Sensor
    {
        std::string id;    ///< as in qkrellm.conf (sensors::hwmonSensorId)
        std::string chip;  ///< "coretemp"
        std::string label; ///< "Core 0", "cpu_fan"
        bool temperature = true;
    };
    struct Mount
    {
        std::string mountPoint;
        std::string fsType;
    };
    std::vector<Sensor> sensors;         ///< discovery order
    std::vector<Mount> mounts;           ///< /proc/self/mounts order, each point once
    std::vector<std::string> interfaces; ///< sorted
    std::vector<std::string> wireless;   ///< sorted; those with <sysClassNet>/<name>/wireless
};

[[nodiscard]] DeviceCatalog discoverDevices(const std::string& hwmonRoot = "/sys/class/hwmon",
                                            const std::string& mountsPath = "/proc/self/mounts",
                                            const std::string& sysClassNet = "/sys/class/net");

} // namespace qk::core
