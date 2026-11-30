// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

namespace qk::sensors {

/// Re-readable kernel text file (/proc, /sys). Opens once (O_RDONLY | O_CLOEXEC) and
/// re-reads with pread(fd, …, 0) into an owned buffer, so steady-state reads do not
/// allocate. The buffer grows (doubling) only when a file no longer fits, e.g. once at
/// startup for a large /proc/stat.
class ProcFile
{
public:
    enum class Mode : std::uint8_t {
        /// procfs seq files may arrive in chunks: read until a read returns 0 (EOF).
        Stream,
        /// A sysfs attribute is produced whole by one show() call: a read shorter than the
        /// buffer is the complete file, so one pread per read() instead of two.
        Attribute,
    };

    explicit ProcFile(const char* path, std::size_t initialCapacity = std::size_t{16} * 1024,
                      Mode mode = Mode::Stream);
    ~ProcFile();
    ProcFile(const ProcFile&) = delete;
    ProcFile& operator=(const ProcFile&) = delete;
    ProcFile(ProcFile&& other) noexcept;
    ProcFile& operator=(ProcFile&& other) noexcept;

    [[nodiscard]] bool isOpen() const { return m_fd >= 0; }

    /// Reads the whole file. The view stays valid until the next read() or destruction.
    /// std::nullopt if the file is not open or a read error occurs.
    [[nodiscard]] std::optional<std::string_view> read();

    /// Closes and opens `path` again, keeping the buffer (no allocation). For files whose
    /// object went away and may come back (a network interface). Returns isOpen().
    bool reopen(const char* path);

    /// Current buffer capacity (exposed for tests).
    [[nodiscard]] std::size_t capacity() const { return m_capacity; }

private:
    int m_fd = -1;
    std::unique_ptr<char[]> m_buffer;
    std::size_t m_capacity = 0;
    Mode m_mode = Mode::Stream;
};

} // namespace qk::sensors
