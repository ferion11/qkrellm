// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/session.h"

#include "app/layout.h"
#include "app/windowsetup.h"
#include "ui/mainwindow.h"

#include <QMenu>
#include <QSystemTrayIcon>

#include <chrono>
#include <utility>

namespace qk::app {

namespace {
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
    , m_window(std::make_unique<ui::MainWindow>(m_registry))
{
    buildLayout(m_config, m_registry, m_sampler, *m_window);
    connect(&m_sampler, &core::Sampler::sampled, m_window.get(), &ui::MainWindow::refresh);
    applyWindowOptions(*m_window, m_config.window);
    m_menu = createAppMenu(m_window.get(), [this] { emit preferencesRequested(); });
    m_window->addActions(m_menu->actions()); // right click on the window
    m_window->setContextMenuPolicy(Qt::ActionsContextMenu);
    m_window->setWindowIcon(appIcon());
    setTray(m_config.window.trayIcon);
}

AppSession::~AppSession() = default;

void AppSession::apply(core::Config config)
{
    const bool running = m_sampler.isRunning();
    m_sampler.stop();
    m_sampler.clearMonitors();
    m_window->clearPanels();
    buildLayout(config, m_registry, m_sampler, *m_window);

    const bool visible = m_window->isVisible();
    const QPoint position = m_window->pos();
    applyWindowOptions(*m_window, config.window); // hides the window: flags need a re-show
    if (visible) {
        m_window->move(position);
        m_window->show();
    }
    m_config = std::move(config);
    setTray(m_config.window.trayIcon);
    m_window->refresh();
    if (running) {
        m_sampler.start();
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
