// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/config.h"
#include "core/devicecatalog.h"

#include <QDialog>

#include <array>
#include <map>
#include <string>
#include <utility>
#include <vector>

class QCheckBox;
class QComboBox;
class QFontComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QTableWidget;

namespace qk::ui {

/// Edits a copy of the configuration: panel order and enabled types, per-type options, device
/// selections with labels, window options. Created when the user opens it and deleted when
/// closed: it uses Qt's standard widgets and system fonts, which the panels avoid (ADR 0011),
/// so that cost is only paid while configuring. Widgets carry object names
/// ("cpu.chartHeight", "sensors.devices", ...) for tests.
class PreferencesDialog final : public QDialog
{
    Q_OBJECT

public:
    PreferencesDialog(core::Config config, core::DeviceCatalog catalog, QWidget* parent = nullptr);

    /// The configuration as currently edited.
    [[nodiscard]] core::Config config() const;

signals:
    /// Apply was pressed with this configuration.
    void applyRequested(const qk::core::Config& config);
    /// OK was pressed: apply this configuration and, if that worked, close the dialog
    /// (accept()); if it failed, the dialog stays open with the user's edits.
    void acceptRequested(const qk::core::Config& config);

private:
    /// Widgets of one panel type's page (null when the type has no such option).
    struct KindWidgets
    {
        QCheckBox* aggregate = nullptr;
        QCheckBox* perCpu = nullptr;
        QCheckBox* chart = nullptr;
        QSpinBox* chartHeight = nullptr;
        QCheckBox* showTotal = nullptr;
        QCheckBox* showBytes = nullptr;
        QCheckBox* fanUnit = nullptr;
        QCheckBox* percent = nullptr;
        QLineEdit* label = nullptr;
        QCheckBox* automatic = nullptr;
        QTableWidget* devices = nullptr;
    };

    /// One field of a plugin's page: the widget and the text it means when the value is the
    /// default (the key is then left out of the file). Written only once the user edited it.
    struct PluginField
    {
        std::string key;
        QWidget* widget = nullptr;
        QString defaultText;
    };
    /// Widgets of one plugin's page; no fields when the plugin is not installed.
    struct PluginWidgets
    {
        std::string name;
        bool found = false;
        std::vector<PluginField> fields;
    };

    QWidget* generalPage();
    QWidget* kindPage(core::PanelKind kind);
    QWidget* pluginPage(const std::string& name);
    [[nodiscard]] const core::DeviceCatalog::Plugin* pluginInfo(const std::string& name) const;
    /// Plugins of the order list: configured ones in place, other installed ones after.
    [[nodiscard]] std::vector<std::string> pluginNames() const;
    /// Writes a plugin page's values into `settings[name]`: only those that differ from the
    /// plugin's defaults (undeclared keys of the file are kept).
    void pluginSettingsInto(const PluginWidgets& w,
                            std::map<std::string, core::PluginSettings>& all) const;
    QTableWidget* deviceTable(core::PanelKind kind, QWidget* page);

    core::Config m_original;
    core::DeviceCatalog m_catalog;
    QListWidget* m_order = nullptr;
    QCheckBox* m_decorations = nullptr;
    QCheckBox* m_skipTaskbar = nullptr;
    QCheckBox* m_alwaysOnTop = nullptr;
    QCheckBox* m_trayIcon = nullptr;
    QCheckBox* m_singleInstance = nullptr;
    QComboBox* m_theme = nullptr;
    QComboBox* m_font = nullptr;
    QFontComboBox* m_fontFamily = nullptr;
    bool m_fontFamilyChosen = false; ///< the user picked a family (else keep the configured one)
    QSpinBox* m_fontSize = nullptr;
    QLineEdit* m_dateFormat = nullptr;
    QLineEdit* m_timeFormat = nullptr;
    QLabel* m_clockPreview = nullptr;
    std::array<KindWidgets, core::kPanelKindCount> m_kinds{};
    std::vector<PluginWidgets> m_plugins;
};

} // namespace qk::ui

Q_DECLARE_METATYPE(qk::core::Config)
