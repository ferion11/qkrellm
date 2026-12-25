// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/config.h"
#include "core/metricregistry.h"
#include "core/sampler.h"
#include "pluginhost/plugininstances.h"

#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>
#include <memory>

class QMenu;
class QSystemTrayIcon;

namespace qk::ui {
class MainWindow;
class AboutDialog;
class PreferencesDialog;
} // namespace qk::ui

namespace qk::app {

/// Everything the running configuration builds: monitors (in the sampler), the main window's
/// panels, its window flags, the shared menu and the optional tray icon. apply() rebuilds them
/// from a new configuration without restarting. The metric registry is kept across apply():
/// rebuilt monitors get the same handles for the same ids, so charts keep their history.
class AppSession final : public QObject
{
    Q_OBJECT

public:
    /// `configPath`: where the preferences save (empty in tests).
    AppSession(core::Config config, QString configPath, QObject* parent = nullptr);
    ~AppSession() override;
    AppSession(const AppSession&) = delete;
    AppSession& operator=(const AppSession&) = delete;
    AppSession(AppSession&&) = delete;
    AppSession& operator=(AppSession&&) = delete;

    [[nodiscard]] ui::MainWindow& window() { return *m_window; }
    [[nodiscard]] const core::Config& config() const { return m_config; }
    [[nodiscard]] core::Sampler& sampler() { return m_sampler; }
    [[nodiscard]] core::MetricRegistry& registry() { return m_registry; }
    [[nodiscard]] const QString& configPath() const { return m_configPath; }
    /// The plugin instances kept across apply() (tests).
    [[nodiscard]] const pluginhost::PluginInstances& plugins() const { return m_plugins; }
    /// The tray icon, or nullptr when it is off.
    [[nodiscard]] QSystemTrayIcon* tray() const { return m_tray; }

    /// Rebuilds monitors and panels, re-applies the window options (the window stays shown,
    /// where it was) and adds or removes the tray icon. Does not write the file.
    void apply(core::Config config);

    /// Shows the window (hidden from the tray, minimized or behind others) and raises it:
    /// what a second launch asks for (SingleInstance).
    void showWindow();

    /// Opens the preferences (or raises them when open). Connected to preferencesRequested.
    void openPreferences();
    /// The open preferences dialog, or nullptr.
    [[nodiscard]] ui::PreferencesDialog* preferences() const;

    /// Opens "About qkrellm" (or raises it when open).
    void openAbout();
    /// The open About dialog, or nullptr.
    [[nodiscard]] ui::AboutDialog* about() const;

    /// Saves `config` to configPath() and applies it. When the file cannot be written —
    /// it has a syntax error (replacing it would lose the user's text), it comes from a newer
    /// qkrellm, or the disk refuses — the error handler gets the reason and nothing changes.
    bool applyAndSave(const core::Config& config);
    /// Replaces the error display (a message box by default; tests capture the text).
    void setErrorHandler(std::function<void(const QString&)> handler);

signals:
    /// "Preferences…" was chosen in the window or tray menu.
    void preferencesRequested();

private:
    void setTray(bool on);

    core::Config m_config;
    QString m_configPath;
    core::MetricRegistry m_registry;
    /// After the registry, before the sampler: the sampler releases its share of the plugin
    /// monitors first, then the instances are destroyed.
    pluginhost::PluginInstances m_plugins;
    core::Sampler m_sampler;
    std::unique_ptr<ui::MainWindow> m_window;
    QMenu* m_menu = nullptr;           // child of the window
    QSystemTrayIcon* m_tray = nullptr; // child of the window, or nullptr
    QPointer<ui::PreferencesDialog> m_preferences;
    QPointer<ui::AboutDialog> m_about;
    std::function<void(const QString&)> m_showError;
};

} // namespace qk::app
