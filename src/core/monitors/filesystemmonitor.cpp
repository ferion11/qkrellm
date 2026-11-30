// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/monitors/filesystemmonitor.h"

#include "sensors/procfile.h"

#include <cerrno>
#include <limits>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace qk::core {

namespace {
constexpr std::size_t kMountsCapacity = std::size_t{16} * 1024;
} // namespace

std::optional<sensors::FsUsage> FilesystemMonitor::statvfs(const std::string& path)
{
    struct statvfs st{};
    if (::statvfs(path.c_str(), &st) != 0) {
        return std::nullopt;
    }
    return sensors::fsUsage(st.f_blocks, st.f_bfree, st.f_bavail, st.f_frsize);
}

bool FilesystemMonitor::isMountPoint(const std::string& path)
{
    if (path == "/") {
        return true;
    }
    // Linux >= 5.8 says it directly; needs no read permission on the mount root (an ESP
    // mounted with umask=0077) and recognises bind mounts of the same filesystem.
    struct statx stx{};
    if (::statx(AT_FDCWD, path.c_str(), AT_NO_AUTOMOUNT, STATX_BASIC_STATS, &stx) != 0) {
        return false; // does not exist (or cannot be reached at all)
    }
    if ((stx.stx_attributes_mask & STATX_ATTR_MOUNT_ROOT) != 0) {
        return (stx.stx_attributes & STATX_ATTR_MOUNT_ROOT) != 0;
    }
    // Older kernels: on another device than its parent. Unreadable: let statvfs decide.
    const int fd = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) {
        return errno == EACCES;
    }
    struct stat self{};
    struct stat parent{};
    const bool mounted = ::fstat(fd, &self) == 0 && ::fstatat(fd, "..", &parent, 0) == 0 &&
                         self.st_dev != parent.st_dev;
    ::close(fd);
    return mounted;
}

FilesystemMonitor::FilesystemMonitor(MetricRegistry& registry,
                                     const std::vector<std::string>& mountPoints,
                                     const std::string& mountsPath, StatFn stat, MountedFn mounted)
    : m_registry(&registry)
    , m_stat(stat ? std::move(stat) : StatFn(&FilesystemMonitor::statvfs))
    , m_mounted(mounted ? std::move(mounted) : MountedFn(&FilesystemMonitor::isMountPoint))
{
    if (!mountPoints.empty()) {
        for (const std::string& point : mountPoints) {
            add(point);
        }
    } else {
        sensors::ProcFile file(mountsPath.c_str(), kMountsCapacity);
        const auto text = file.read();
        if (!text) {
            return;
        }
        for (const sensors::MountEntry& m :
             sensors::selectDiskMounts(sensors::parseMounts(*text))) {
            add(m.mountPoint);
        }
    }
    sample();
}

void FilesystemMonitor::add(const std::string& mountPoint)
{
    const std::string id = "fs:" + mountPoint;
    m_mounts.push_back({
        .mountPoint = mountPoint,
        .used = m_registry->add(
            {.id = id + ".used", .label = mountPoint, .unit = MetricUnit::Fraction}),
        .usedBytes = m_registry->add(
            {.id = id + ".used.bytes", .label = mountPoint, .unit = MetricUnit::Bytes}),
        .totalBytes = m_registry->add(
            {.id = id + ".total.bytes", .label = mountPoint, .unit = MetricUnit::Bytes}),
    });
}

void FilesystemMonitor::sample()
{
    constexpr float kMissing = std::numeric_limits<float>::quiet_NaN();
    for (const Mount& m : m_mounts) {
        if (!m_mounted(m.mountPoint)) {
            m_registry->push(m.used, kMissing);
            m_registry->push(m.usedBytes, kMissing);
            m_registry->push(m.totalBytes, kMissing);
            continue;
        }
        const auto usage = m_stat(m.mountPoint);
        if (!usage) {
            continue; // unmounted or unreachable: no new point
        }
        m_registry->push(m.used, static_cast<float>(usage->fraction));
        m_registry->push(m.usedBytes, static_cast<float>(usage->used));
        m_registry->push(m.totalBytes, static_cast<float>(usage->total));
    }
}

} // namespace qk::core
