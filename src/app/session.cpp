// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/session.h"

#include "app/layout.h"
#include "app/windowsetup.h"
#include "app/x11windowstate.h"
#include "core/devicecatalog.h"
#include "ui/aboutdialog.h"
#include "ui/mainwindow.h"
#include "ui/preferencesdialog.h"
#include "ui/themeloader.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMenu>
#include <QMessageBox>
#include <QSettings>
#include <QSystemTrayIcon>

#include <chrono>
#include <utility>

namespace qk::app {

namespace {

/// The configured theme; problems (unknown name, bad keys) are logged, never fatal.
ui::Theme themeFor(const core::Config& config)
{
    const ui::ThemeLoad load = ui::themeNamed(config.theme);
    for (const std::string& warning : load.warnings) {
        qWarning("qkrellm: theme: %s", warning.c_str());
    }
    return load.theme;
}

// Enough history for a chart a few hundred pixels wide (one sample per pixel column).
constexpr std::size_t kHistoryLength = 256;
constexpr std::chrono::milliseconds kSampleInterval{1000};
} // namespace

AppSession::AppSession(core::Config config, QString configPath, QObject* parent)
    : QObject(parent)
    , m_config(std::move(config))
    , m_configPath(std::move(configPath))
    , m_registry(kHistoryLength)
    , m_sampler(kSampleInterval)
    , m_window(std::make_unique<ui::MainWindow>(
          m_registry, themeFor(m_config),
          ui::makeTextRenderer(m_config, qGuiApp->devicePixelRatio())))
{
    buildLayout(m_config, m_registry, m_sampler, *m_window, &m_plugins);
    connect(&m_sampler, &core::Sampler::sampled, m_window.get(), &ui::MainWindow::refresh);
    applyWindowOptions(*m_window, m_config.window);
    m_menu = createAppMenu(
        m_window.get(), [this] { emit preferencesRequested(); }, [this] { openAbout(); });
    m_window->addActions(m_menu->actions()); // right click on the window
    m_window->setContextMenuPolicy(Qt::ActionsContextMenu);
    m_window->setWindowIcon(appIcon());
    setTray(m_config.window.trayIcon);
    connect(this, &AppSession::preferencesRequested, this, &AppSession::openPreferences);
    // Out of the taskbar / on top: asked of the window manager each time the window is
    // mapped again (shown at start, re-shown by apply() or the tray); withdrawing drops them.
    connect(m_window.get(), &ui::MainWindow::exposedAfterShow, this,
            [this] { requestX11WindowStates(*m_window, m_config.window); });
    m_showError = [this](const QString& message) {
        QMessageBox::warning(m_preferences ? static_cast<QWidget*>(m_preferences.data())
                                           : m_window.get(),
                             tr("qkrellm"), message);
    };
}

AppSession::~AppSession()
{
    delete m_preferences; // top-levels of their own: not deleted with the window
    delete m_about;
}

void AppSession::showWindow()
{
    m_window->setWindowState(m_window->windowState() & ~Qt::WindowMinimized);
    m_window->show();
    m_window->raise();
    m_window->activateWindow();
}

ui::PreferencesDialog* AppSession::preferences() const
{
    return m_preferences.data();
}

void AppSession::openPreferences()
{
    if (m_preferences) {
        m_preferences->show();
        m_preferences->raise();
        m_preferences->activateWindow();
        return;
    }
    // Built when asked: the dialog and the device scan cost nothing until then.
    core::DeviceCatalog catalog = core::discoverDevices();
    catalog.plugins = pluginhost::PluginLoader::discover(); // dlopen + dlclose each
    m_preferences = new ui::PreferencesDialog(m_config, std::move(catalog));
    m_preferences->setAttribute(Qt::WA_DeleteOnClose);
    // With the main window hidden from the tray, the dialog is the last visible window:
    // closing it must not quit qkrellm.
    m_preferences->setAttribute(Qt::WA_QuitOnClose, false);
    connect(m_preferences, &ui::PreferencesDialog::applyRequested, this, &AppSession::applyAndSave);
    connect(m_preferences, &ui::PreferencesDialog::acceptRequested, this,
            [this](const core::Config& config) {
                if (applyAndSave(config) && m_preferences) {
                    m_preferences->accept(); // on failure the edits stay for another try
                }
            });
    m_preferences->show();
}

ui::AboutDialog* AppSession::about() const
{
    return m_about.data();
}

void AppSession::openAbout()
{
    if (!m_about) {
        m_about = new ui::AboutDialog(appIcon());
        m_about->setAttribute(Qt::WA_DeleteOnClose);
        m_about->setAttribute(Qt::WA_QuitOnClose, false); // as the preferences
    }
    m_about->show();
    m_about->raise();
    m_about->activateWindow();
}

bool AppSession::applyAndSave(const core::Config& config)
{
    QString problem;
    if (!QDir().mkpath(QFileInfo(m_configPath).absolutePath())) {
        problem = tr("Cannot create the folder of %1.").arg(m_configPath);
    } else {
        QSettings settings(m_configPath, QSettings::IniFormat);
        if (settings.value(QStringLiteral("configVersion")).toInt() > core::Config::kVersion) {
            problem =
                tr("%1 was written by a newer qkrellm; it is left unchanged.").arg(m_configPath);
        } else if (QFileInfo::exists(m_configPath) && settings.status() == QSettings::FormatError) {
            problem = tr("%1 has a syntax error; fix or remove it, it is left unchanged.")
                          .arg(m_configPath);
        } else if (!core::saveConfig(config, settings)) {
            problem = tr("Cannot write %1.").arg(m_configPath);
        }
    }
    if (!problem.isEmpty()) {
        m_showError(problem);
        return false;
    }
    apply(config);
    return true;
}

void AppSession::setErrorHandler(std::function<void(const QString&)> handler)
{
    m_showError = std::move(handler);
}

void AppSession::apply(core::Config config)
{
    const bool running = m_sampler.isRunning();
    m_sampler.stop();
    m_sampler.clearMonitors();
    m_window->clearPanels();
    m_window->setTheme(themeFor(config));
    m_window->setTextRenderer(ui::makeTextRenderer(config, m_window->devicePixelRatioF()));
    buildLayout(config, m_registry, m_sampler, *m_window, &m_plugins);
    m_window->adjustSize(); // the theme's panel width or the font may change the size

    const bool visible = m_window->isVisible();
    const QPoint position = m_window->pos();
    applyWindowOptions(*m_window, config.window); // hides the window: flags need a re-show
    if (visible) {
        m_window->move(position);
        m_window->show();
    }
    m_config = std::move(config);
    if (m_tray != nullptr && !m_config.window.trayIcon && !m_window->isVisible()) {
        // Hidden from the tray and the tray goes away: show the window, the only way back.
        m_window->move(position);
        m_window->show();
    }
    setTray(m_config.window.trayIcon);
    m_window->refresh();
    if (running) {
        m_sampler.start();
    }
    if (m_window->isVisible()) {
        // Flags unchanged: no re-show, so no exposedAfterShow; ask now.
        requestX11WindowStates(*m_window, m_config.window);
    }
}

void AppSession::setTray(bool on)
{
    if (on && m_tray == nullptr) {
        m_tray = createTrayIcon(*m_window, m_menu);
        if (!QSystemTrayIcon::isSystemTrayAvailable()) {
            qWarning("qkrellm: no system tray yet; the icon appears when one starts");
        }
    } else if (!on && m_tray != nullptr) {
        delete m_tray;
        m_tray = nullptr;
    }
}

} // namespace qk::app
