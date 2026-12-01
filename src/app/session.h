// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/config.h"
#include "core/metricregistry.h"
#include "core/sampler.h"

#include <QObject>
#include <QString>

#include <memory>

class QMenu;
class QSystemTrayIcon;

namespace qk::ui {
class MainWindow;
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
    /// The tray icon, or nullptr when it is off.
    [[nodiscard]] QSystemTrayIcon* tray() const { return m_tray; }

    /// Rebuilds monitors and panels, re-applies the window options (the window stays shown,
    /// where it was) and adds or removes the tray icon. Does not write the file.
    void apply(core::Config config);

signals:
    /// "Preferences…" was chosen in the window or tray menu.
    void preferencesRequested();

private:
    void setTray(bool on);

    core::Config m_config;
    QString m_configPath;
    core::MetricRegistry m_registry;
    core::Sampler m_sampler;
    std::unique_ptr<ui::MainWindow> m_window;
    QMenu* m_menu = nullptr;           // child of the window
    QSystemTrayIcon* m_tray = nullptr; // child of the window, or nullptr
};

} // namespace qk::app
