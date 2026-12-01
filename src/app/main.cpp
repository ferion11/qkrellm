// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/layout.h"
#include "app/startupprobe.h"
#include "app/windowsetup.h"
#include "core/config.h"
#include "core/metricregistry.h"
#include "core/sampler.h"
#include "core/version.h"
#include "ui/mainwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QMenu>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTimer>

#include <chrono>
#include <cstdio>
#include <string>

namespace {
// Enough history for a chart a few hundred pixels wide (one sample per pixel column).
constexpr std::size_t kHistoryLength = 256;
constexpr std::chrono::milliseconds kSampleInterval{1000};

/// Reads the configuration file (absent = defaults); problems are logged, never fatal.
qk::core::Config loadConfiguration(const QString& path)
{
    const QSettings settings(path, QSettings::IniFormat);
    const qk::core::ConfigLoad load = qk::core::loadConfig(settings);
    for (const std::string& warning : load.warnings) {
        qWarning("qkrellm: config: %s", warning.c_str());
    }
    if (load.newerThanSupported) {
        qWarning("qkrellm: config: %s is from a newer qkrellm (version %d); it will not be "
                 "modified",
                 qPrintable(path), load.fileVersion);
    }
    return load.config;
}
} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("qkrellm"));
    QApplication::setApplicationVersion(qk::core::versionString());
    QApplication::setDesktopFileName(QStringLiteral("io.github.ferion11.qkrellm"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Lightweight Qt6 system monitor"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption exitAfterFirstPaint(
        QStringLiteral("exit-after-first-paint"),
        QStringLiteral("Print 'first-paint-ms=<n>' and quit after the first paint (benchmarks)."));
    parser.addOption(exitAfterFirstPaint);
    const QCommandLineOption configOption(
        QStringLiteral("config"),
        QStringLiteral("Read the configuration from <path> (default: %1).")
            .arg(qk::core::defaultConfigPath()),
        QStringLiteral("path"), qk::core::defaultConfigPath());
    parser.addOption(configOption);
    parser.process(app);

    const qk::core::Config config = loadConfiguration(parser.value(configOption));

    qk::core::MetricRegistry registry(kHistoryLength);
    qk::core::Sampler sampler(kSampleInterval);
    qk::ui::MainWindow window(registry);
    qk::app::buildLayout(config, registry, sampler, window);
    QObject::connect(&sampler, &qk::core::Sampler::sampled, &window, &qk::ui::MainWindow::refresh);

    qk::app::applyWindowOptions(window, config.window);
    QMenu* menu = qk::app::createAppMenu(&window);
    window.addActions(menu->actions()); // right click on the window
    window.setWindowIcon(qk::app::appIcon());
    if (config.window.trayIcon) {
        qk::app::createTrayIcon(window, menu);
        if (!QSystemTrayIcon::isSystemTrayAvailable()) {
            qWarning("qkrellm: no system tray yet; the icon appears when one starts");
        }
    }
    window.setContextMenuPolicy(Qt::ActionsContextMenu);
    // The compositor places windows on Wayland: nothing to restore or save there.
    if (QGuiApplication::platformName() != u"wayland") {
        const QString statePath = qk::app::defaultStatePath();
        if (const auto position = qk::app::loadWindowPosition(statePath)) {
            window.move(*position);
        }
        const auto save = [&window, statePath] {
            qk::app::saveWindowPosition(statePath, window.pos());
        };
        QObject::connect(&app, &QCoreApplication::aboutToQuit, &window, save);
        // Also shortly after a move: a session that ends (X server gone, SIGTERM) does not
        // run aboutToQuit. One write per drag, not per pixel.
        auto* saveSoon = new QTimer(&window);
        saveSoon->setSingleShot(true);
        saveSoon->setInterval(std::chrono::seconds(2));
        QObject::connect(saveSoon, &QTimer::timeout, &window, save);
        QObject::connect(&window, &qk::ui::MainWindow::moved, saveSoon,
                         qOverload<>(&QTimer::start));
    }

    if (parser.isSet(exitAfterFirstPaint)) {
        QObject::connect(&window, &qk::ui::MainWindow::firstPaintDone, &app, [] {
            // Read the clock from a queued call: by then the whole frame (children included)
            // has been painted and flushed.
            QTimer::singleShot(0, qApp, [] {
                const auto ms = qk::app::msSinceProcessStart();
                std::printf("first-paint-ms=%lld\n", ms.value_or(-1));
                std::fflush(stdout);
                QCoreApplication::quit();
            });
        });
    }

    window.show();
    sampler.start();
    return QApplication::exec();
}
