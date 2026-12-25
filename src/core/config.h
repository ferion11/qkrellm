// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class QSettings;
class QString;

namespace qk::core {

/// The built-in panel types, one configuration section each (M3 design, approach A).
enum class PanelKind : std::uint8_t {
    Host, ///< the machine's host name (configVersion 2)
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
inline constexpr std::size_t kPanelKindCount = 13;

/// Section name in the file ("clock", "cpu", ...): lower case, stable.
[[nodiscard]] std::string_view panelKindKey(PanelKind kind);
[[nodiscard]] std::optional<PanelKind> panelKindFromKey(std::string_view key);

/// Panel text: the bitmap atlases (default, ADR 0011) or a system font.
enum class FontKind : std::uint8_t {
    Bitmap,
    System,
};
inline constexpr int kMinFontSize = 6;  ///< px
inline constexpr int kMaxFontSize = 32; ///< px

inline constexpr int kMinChartHeight = 4;   ///< px
inline constexpr int kMaxChartHeight = 200; ///< px

/// Options of one panel type. Each applies only to some types (docs/configuration.md);
/// the others keep their defaults and are neither read nor written.
struct PanelConfig
{
    bool enabled = true;
    bool chart = true;                ///< cpu, mem, swap, disk, net, sensors (CPU temperature)
    std::optional<int> chartHeight;   ///< same types; nullopt = the theme's chart height
    bool showTotal = true;            ///< mem, swap, fs (bytes): "7.1G / 62G" rather than "7.1G"
    bool showBytes = false;           ///< fs: used space in bytes rather than a percentage
    bool aggregate = true;            ///< cpu: the all-CPU chart
    bool perCpu = false;              ///< cpu: one chart per logical CPU
    bool fanUnit = true;              ///< sensors: "5300rpm" rather than "5300"
    bool percent = true;              ///< wifi: the signal as "48%" rather than "-76dBm"
    std::vector<std::string> devices; ///< net/fs/sensors selection; empty = automatic
    /// labels[i] is the user's label for devices[i]; "" or a missing entry = the default.
    /// loadConfig() always fills it to devices.size().
    std::vector<std::string> labels;
    /// The label of devices[i], or "" for the default.
    [[nodiscard]] std::string_view deviceLabel(std::size_t i) const
    {
        return i < labels.size() ? std::string_view(labels[i]) : std::string_view();
    }
    /// cpu (aggregate), load, mem, swap, disk, uptime: the user's label; "" = the default.
    std::string label; ///< also host: replaces the host name
};

/// File key of `kind`'s device list: "interfaces" (net), "mounts" (fs), "show" (sensors);
/// empty for the other kinds.
[[nodiscard]] std::string_view devicesKey(PanelKind kind);

/// Main window behaviour ([Window]). Defaults: a normal window; the tray icon is off by
/// default and outside the resource budget (ADR 0014).
struct WindowConfig
{
    bool decorations = true; ///< false: no title bar; moved by dragging it
    bool skipTaskbar = false;
    bool alwaysOnTop = false;
    bool trayIcon = false;
};

/// An enabled plugin and its place in the stack (`plugin.<name>` in `order`).
struct PluginPlacement
{
    std::string name;               ///< file basename, [a-z0-9-]+
    std::optional<PanelKind> after; ///< the built-in kind it follows; nullopt = top
};

/// [plugin.<name>] as written: key -> text (a list joined with ", "). Validated only when
/// the plugin is created (pluginhost::PluginOptions): the plugin declares its options.
using PluginSettings = std::map<std::string, std::string>;

/// Setting text as plugins read it (pluginhost) and the preferences show it: "true"/"false"
/// or "1"/"0" in any case, around spaces.
[[nodiscard]] std::optional<bool> parseSettingBool(std::string_view text);
/// A whole decimal number around spaces, nothing else.
[[nodiscard]] std::optional<std::int64_t> parseSettingInt(std::string_view text);

/// [a-z0-9-]+ (a plugin's file is <name>.so).
[[nodiscard]] bool isValidPluginName(std::string_view name);

/// The user's configuration (docs/configuration.md). Plain data; defaults reproduce the
/// layout qkrellm had before it was configurable.
struct Config
{
    /// 2: the "host" panel (version 1 orders get it at the top).
    static constexpr int kVersion = 2;

    std::vector<PanelKind> order;         ///< every kind exactly once, top to bottom
    std::vector<PluginPlacement> plugins; ///< enabled plugins in stack order; default none
    /// Every [plugin.<name>] section, enabled or not (kept like unknown keys elsewhere).
    std::map<std::string, PluginSettings> pluginSettings;
    std::array<PanelConfig, kPanelKindCount> panels{};
    WindowConfig window{};
    bool singleInstance = true;       ///< a second launch shows the running window (ADR 0018)
    std::string dateFormat = "MM-dd"; ///< clock row's label (core::ClockFormat pattern)
    std::string timeFormat = "HH:mm"; ///< clock row's value
    std::string theme = "dark";       ///< built-in name or a user theme directory
    FontKind font = FontKind::Bitmap;
    std::string fontFamily; ///< font=system: family, "" = the application font
    int fontSize = 9;       ///< font=system: pixel size

    [[nodiscard]] PanelConfig& panel(PanelKind kind);
    [[nodiscard]] const PanelConfig& panel(PanelKind kind) const;
};

/// Default order host, clock, cpu, load, mem, swap, disk, fs, net, wifi, sensors, battery,
/// uptime;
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
/// holds a configVersion newer than Config::kVersion, or when the existing file could not be
/// parsed (a syntax error of the user's: replacing it would lose their text).
bool saveConfig(const Config& config, QSettings& settings);

/// $XDG_CONFIG_HOME/qkrellm/qkrellm.conf (QStandardPaths::GenericConfigLocation).
[[nodiscard]] QString defaultConfigPath();

} // namespace qk::core
