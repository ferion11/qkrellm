// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/layershell.h"
#include "app/session.h"
#include "app/singleinstance.h"
#include "app/startupprobe.h"
#include "app/windowsetup.h"
#include "core/config.h"
#include "core/version.h"
#include "ui/mainwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFile>
#include <QSettings>
#include <QTimer>

#include <cstdint>
#include <cstdio>
#include <memory>
#include <span>
#include <string>

namespace {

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

/// How the window options are met in a Wayland session (ADR 0019).
enum class WaylandWindow : std::uint8_t {
    Normal,   ///< nothing special asked for, or not a Wayland session
    TopLayer, ///< native, on the top layer (keepOnTopLayer())
    XWayland, ///< QT_QPA_PLATFORM was changed (platformForOptions())
};

/// The platform is chosen by the QApplication constructor, so this runs before it and before
/// the command line is parsed.
WaylandWindow chooseWaylandWindow(std::span<char* const> args)
{
    const QByteArray waylandDisplay = qgetenv("WAYLAND_DISPLAY");
    if (waylandDisplay.isEmpty()) {
        return WaylandWindow::Normal; // do not read the file twice
    }
    QString path = qk::core::defaultConfigPath();
    for (std::size_t i = 1; i < args.size(); ++i) {
        const QByteArrayView arg(args[i]);
        if (arg == "--config" && i + 1 < args.size()) {
            path = QFile::decodeName(args[++i]);
        } else if (arg.startsWith("--config=")) {
            path = QFile::decodeName(arg.sliced(9).toByteArray());
        }
    }
    const QSettings settings(path, QSettings::IniFormat);
    const qk::core::WindowConfig window = qk::core::loadConfig(settings).config.window;
    const QByteArray requested = qgetenv("QT_QPA_PLATFORM");
    if (qk::app::wantsLayerShell(window) && qk::app::layerShellAvailable(requested)) {
        return WaylandWindow::TopLayer;
    }
    const auto platform =
        qk::app::platformForOptions(window, requested, waylandDisplay, qgetenv("DISPLAY"));
    return platform && qputenv("QT_QPA_PLATFORM", *platform) ? WaylandWindow::XWayland
                                                             : WaylandWindow::Normal;
}
} // namespace

int main(int argc, char* argv[])
{
    const WaylandWindow waylandWindow = chooseWaylandWindow({argv, static_cast<std::size_t>(argc)});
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

    // The lock is held whatever the option says, so that a later launch with it on finds this
    // one. Benchmarks and smoke tests (--exit-after-first-paint) always run.
    std::unique_ptr<qk::app::SingleInstance> instance;
    if (!parser.isSet(exitAfterFirstPaint)) {
        // Moved to XWayland, it is still in the Wayland session: an instance started before the
        // window options changed must be found.
        const QString platform = waylandWindow == WaylandWindow::XWayland
                                     ? QStringLiteral("wayland")
                                     : QGuiApplication::platformName();
        instance = std::make_unique<qk::app::SingleInstance>(
            qk::app::runtimeDirectory(),
            qk::app::displayKey(platform, qgetenv("DISPLAY"), qgetenv("WAYLAND_DISPLAY")));
        if (config.singleInstance &&
            instance->state() == qk::app::SingleInstance::State::AlreadyRunning) {
            const bool shown = instance->activateRunning();
            // The answer to a command, not a log entry: qWarning goes to the journal instead of a
            // redirected stderr where Qt is built with journald.
            std::fprintf(stderr,
                         "qkrellm: already running%s (singleInstance=false allows several)\n",
                         shown ? "; showing its window" : "");
            return 0;
        }
    }

    qk::app::AppSession session(config, parser.value(configOption));
    qk::ui::MainWindow& window = session.window();
    if (instance) {
        QObject::connect(instance.get(), &qk::app::SingleInstance::activationRequested, &session,
                         &qk::app::AppSession::showWindow);
    }
    // The compositor places normal windows on Wayland: nothing to restore or save there.
    if (waylandWindow == WaylandWindow::TopLayer && qk::app::isWayland()) {
        qk::app::keepOnTopLayer(window, qk::app::defaultStatePath());
    } else if (!qk::app::isWayland()) {
        qk::app::keepWindowPosition(window, qk::app::defaultStatePath());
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
    session.sampler().start();
    return QApplication::exec();
}
