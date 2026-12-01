// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/devicecatalog.h"

#include "sensors/hwmon.h"
#include "sensors/mounts.h"
#include "sensors/procfile.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string_view>

#include <dirent.h>
#include <sys/stat.h>

namespace qk::core {

namespace {

constexpr std::size_t kMountsCapacity = std::size_t{16} * 1024;

/// Kernel interfaces mounted as filesystems: nothing a user stores files on.
constexpr std::array<std::string_view, 21> kPseudo{
    "proc",      "sysfs",  "devtmpfs", "devpts",    "cgroup",     "cgroup2", "securityfs",
    "pstore",    "bpf",    "debugfs",  "tracefs",   "configfs",   "fusectl", "mqueue",
    "hugetlbfs", "autofs", "efivarfs", "selinuxfs", "rpc_pipefs", "nsfs",    "binfmt_misc",
};

std::vector<std::string> listDir(const std::string& path)
{
    std::vector<std::string> names;
    const std::unique_ptr<DIR, int (*)(DIR*)> dir(::opendir(path.c_str()), ::closedir);
    if (!dir) {
        return names;
    }
    // Setup-only and single-threaded: readdir's static state is not shared.
    while (const dirent* entry = ::readdir(dir.get())) { // NOLINT(concurrency-mt-unsafe)
        const std::string_view name(entry->d_name);
        if (!name.starts_with('.')) {
            names.emplace_back(name);
        }
    }
    std::ranges::sort(names);
    return names;
}

} // namespace

DeviceCatalog discoverDevices(const std::string& hwmonRoot, const std::string& mountsPath,
                              const std::string& sysClassNet)
{
    DeviceCatalog catalog;
    for (const sensors::HwmonSensor& s : sensors::discoverHwmon(hwmonRoot)) {
        catalog.sensors.push_back({
            .id = sensors::hwmonSensorId(s),
            .chip = s.chip,
            .label = s.label,
            .temperature = s.kind == sensors::HwmonSensor::Kind::Temperature,
        });
    }

    sensors::ProcFile file(mountsPath.c_str(), kMountsCapacity);
    if (const auto text = file.read()) {
        for (const sensors::MountEntry& m : sensors::parseMounts(*text)) {
            const bool pseudo = std::ranges::find(kPseudo, m.fsType) != kPseudo.end();
            const bool seen = std::ranges::any_of(
                catalog.mounts, [&](const auto& c) { return c.mountPoint == m.mountPoint; });
            if (!pseudo && !seen) {
                catalog.mounts.push_back({.mountPoint = m.mountPoint, .fsType = m.fsType});
            }
        }
    }

    for (std::string& name : listDir(sysClassNet)) {
        if (name == "lo") {
            continue;
        }
        struct stat st{};
        std::string wireless = sysClassNet;
        wireless.append(1, '/').append(name).append("/wireless");
        if (::stat(wireless.c_str(), &st) == 0) {
            catalog.wireless.push_back(name);
        }
        catalog.interfaces.push_back(std::move(name));
    }
    return catalog;
}

} // namespace qk::core
