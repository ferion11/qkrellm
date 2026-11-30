// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/metricregistry.h"
#include "core/monitor.h"
#include "sensors/mounts.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace qk::core {

/// Space used on filesystems: the configured mount points (any filesystem, tmpfs included),
/// or else local disk filesystems (sensors::selectDiskMounts of /proc/self/mounts, read once
/// at construction). A point that is not mounted (any more) gets NaN, shown as "--" — never
/// the usage of the filesystem underneath. Per mount point it registers "fs:<mountpoint>.used"
/// (Fraction, like df's Use%), ".used.bytes" and ".total.bytes" (Bytes).
/// statvfs is cheap but usage changes slowly: sampled every kPeriodTicks ticks, and once
/// at construction. Mounts added later are not followed.
class FilesystemMonitor final : public Monitor
{
public:
    static constexpr int kPeriodTicks = 10;

    /// statvfs(3) wrapper, replaceable in tests; std::nullopt on failure.
    using StatFn = std::function<std::optional<sensors::FsUsage>(const std::string& path)>;

    /// Whether a path is a mount point; replaceable in tests.
    using MountedFn = std::function<bool(const std::string& path)>;

    explicit FilesystemMonitor(MetricRegistry& registry,
                               const std::vector<std::string>& mountPoints = {},
                               const std::string& mountsPath = "/proc/self/mounts",
                               StatFn stat = {}, MountedFn mounted = {});

    void sample() override;
    [[nodiscard]] int periodTicks() const override { return kPeriodTicks; }

    struct Mount
    {
        std::string mountPoint;
        MetricHandle used = 0;
        MetricHandle usedBytes = 0;
        MetricHandle totalBytes = 0;
    };
    [[nodiscard]] const std::vector<Mount>& mounts() const { return m_mounts; }

    /// The real statvfs(3).
    [[nodiscard]] static std::optional<sensors::FsUsage> statvfs(const std::string& path);
    /// The real check (no allocation): statx's STATX_ATTR_MOUNT_ROOT, or on kernels without
    /// it a directory on another device than its parent.
    [[nodiscard]] static bool isMountPoint(const std::string& path);

private:
    MetricRegistry* m_registry;
    void add(const std::string& mountPoint);

    StatFn m_stat;
    MountedFn m_mounted;
    std::vector<Mount> m_mounts;
};

} // namespace qk::core
