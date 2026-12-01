// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace qk::sensors {

/// One interface of /proc/net/wireless.
/// Kernel: net/wireless/wext-proc.c (wireless_seq_printf_stats), unchanged since 2.6:
///   "%6s: %04x  %3d%c  %3d%c  %3d%c  %6d %6d %6d %6d %6d   %6d"
/// name, status, link quality, level, noise, then discarded/missed counters. Each of the
/// three quality numbers is followed by '.' when the driver updated it, a space otherwise.
/// The level and noise are printed in dBm (already minus 256) when the driver reports dBm
/// (every cfg80211 driver); a wireless interface that is not associated is listed with
/// zeros and no '.', and so is every interface of Wi-Fi 7/MLO hardware (the kernel stopped
/// feeding wireless extensions there, and logs once "uses wireless extensions which will stop
/// working for Wi-Fi 7 hardware; use nl80211" naming the reader). Old drivers that implement
/// wireless extensions themselves have their flags cleared by each read, so a concurrent
/// reader can make a value look not updated.
/// Fixtures: tests/fixtures/proc/<tag>/proc/net/wireless (real captures).
struct WirelessInterface
{
    static constexpr std::size_t kMaxName = 15; ///< IFNAMSIZ - 1

    std::array<char, kMaxName + 1> nameStorage{}; ///< NUL-terminated
    int quality = 0;
    int level = 0; ///< dBm when negative
    int noise = 0;
    bool qualityUpdated = false;
    bool levelUpdated = false;
    bool noiseUpdated = false;

    [[nodiscard]] std::string_view name() const { return {nameStorage.data()}; }
};

/// Parsed /proc/net/wireless. Fixed-size so a reader can hold one without heap allocation.
struct Wireless
{
    /// Interfaces beyond this count are ignored and `truncated` is set.
    static constexpr std::size_t kMaxInterfaces = 16;

    std::array<WirelessInterface, kMaxInterfaces> interfaces{};
    std::size_t count = 0;
    bool truncated = false;

    /// Index of the interface called `name`, if present.
    [[nodiscard]] std::optional<std::size_t> find(std::string_view name) const;
};

/// Parses the text of /proc/net/wireless. The two header lines are skipped; a line without
/// "name:" followed by the status and the three quality numbers, or with a name longer than
/// 15 characters, is ignored. Returns std::nullopt only when the text does not start with
/// the expected header. Pure function: no I/O, no Qt, no allocation.
[[nodiscard]] std::optional<Wireless> parseWireless(std::string_view text);

} // namespace qk::sensors
