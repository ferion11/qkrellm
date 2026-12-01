// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/devicecatalog.h"

#include <qkrellm/plugin.h>

#include <memory>
#include <string>
#include <vector>

namespace qk::pluginhost {

/// Finds plugins by name (<dir>/<name>.so) and dlopens them. A library stays loaded while
/// the loader or anything holding its Loaded pointer (a PluginMonitor) is alive.
/// Search path, first match wins: $QKRELLM_PLUGIN_PATH (':'-separated),
/// $XDG_DATA_HOME/qkrellm/plugins, <executable dir>/../<libdir>/qkrellm/plugins.
/// Constructing one touches no file: nothing happens until load().
class PluginLoader
{
public:
    struct Loaded
    {
        std::string name;                                 ///< "cpufreq"
        std::string dir;                                  ///< absolute directory of the .so
        const qk_plugin_descriptor* descriptor = nullptr; ///< validated, static in the plugin
    };

    PluginLoader();
    ~PluginLoader();
    PluginLoader(const PluginLoader&) = delete;
    PluginLoader& operator=(const PluginLoader&) = delete;
    PluginLoader(PluginLoader&&) = delete;
    PluginLoader& operator=(PluginLoader&&) = delete;

    /// The loaded plugin, or nullptr after one warning ("qkrellm: plugin 'x': ...") when it
    /// is missing or invalid (later calls for the same name return nullptr silently, until
    /// forgetFailures()).
    [[nodiscard]] std::shared_ptr<const Loaded> load(const std::string& name);

    /// Lets the next load() look again for plugins that failed (Apply: one may have been
    /// installed meanwhile).
    void forgetFailures() { m_failed.clear(); }

    /// How many times load() was called (tests: "no plugin enabled = no lookup").
    [[nodiscard]] std::size_t lookups() const { return m_lookups; }

    /// Every valid plugin on the search path (first match per name), with its options, sorted
    /// by name: each is dlopened, read and dlclosed. For the preferences only (I/O, allocates);
    /// invalid files are skipped with a debug message.
    [[nodiscard]] static std::vector<core::DeviceCatalog::Plugin> discover();

    /// The directories searched, in order (existing or not).
    [[nodiscard]] static std::vector<std::string> searchPath();

private:
    struct Library;
    std::vector<std::shared_ptr<Library>> m_libraries;
    std::vector<std::string> m_failed;
    std::size_t m_lookups = 0;
};

} // namespace qk::pluginhost
