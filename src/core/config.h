// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class QSettings;
class QString;

namespace qk::core {

/// The built-in panel types, one configuration section each (M3 design, approach A).
enum class PanelKind : std::uint8_t {
    Clock,
    Cpu,
    Load,
    Mem,
    Swap,
    Disk,
    Fs,
    Net,
    Wifi,
    Sensors,
    Battery,
    Uptime,
};
inline constexpr std::size_t kPanelKindCount = 12;

/// Section name in the file ("clock", "cpu", ...): lower case, stable.
[[nodiscard]] std::string_view panelKindKey(PanelKind kind);
[[nodiscard]] std::optional<PanelKind> panelKindFromKey(std::string_view key);

struct PanelConfig
{
    bool enabled = true;
};

/// The user's configuration (docs/configuration.md). Plain data; defaults reproduce the
/// layout qkrellm had before it was configurable.
struct Config
{
    static constexpr int kVersion = 1;

    std::vector<PanelKind> order; ///< every kind exactly once, top to bottom
    std::array<PanelConfig, kPanelKindCount> panels{};

    [[nodiscard]] PanelConfig& panel(PanelKind kind);
    [[nodiscard]] const PanelConfig& panel(PanelKind kind) const;
};

/// Default order clock, cpu, load, mem, swap, disk, fs, net, wifi, sensors, battery, uptime;
/// everything enabled except wifi.
[[nodiscard]] Config defaultConfig();

struct ConfigLoad
{
    Config config;
    std::vector<std::string> warnings; ///< one per rejected value, for the log
    int fileVersion = 0;               ///< 0 = no file (or an empty one)
    bool newerThanSupported = false;   ///< written by a newer qkrellm: never overwrite
};

/// Reads `settings` (INI). Never fails: unknown keys are ignored, invalid values fall back
/// to the default with a warning, an unreadable file gives the defaults. Older versions are
/// migrated in memory; the file itself is only rewritten by saveConfig().
[[nodiscard]] ConfigLoad loadConfig(const QSettings& settings);

/// Writes every value and configVersion. Returns false and writes nothing when `settings`
/// holds a configVersion newer than Config::kVersion.
bool saveConfig(const Config& config, QSettings& settings);

/// $XDG_CONFIG_HOME/qkrellm/qkrellm.conf (QStandardPaths::GenericConfigLocation).
[[nodiscard]] QString defaultConfigPath();

} // namespace qk::core
