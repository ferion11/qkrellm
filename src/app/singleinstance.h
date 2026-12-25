// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <cstdint>

namespace qk::app {

/// Finds out whether qkrellm already runs for this user and display (ADR 0018). The running
/// one holds an flock() on `<directory>/qkrellm-<key>.lock`, which the kernel releases however
/// it ends, and listens on `qkrellm-<key>.sock` (a UNIX datagram socket): any datagram asks
/// it to show its window. Nothing runs while no other instance starts.
class SingleInstance final : public QObject
{
    Q_OBJECT

public:
    enum class State : std::uint8_t {
        Primary,        ///< the first one: holds the lock until destroyed
        AlreadyRunning, ///< another process holds it
        Unavailable,    ///< the lock file cannot be used: nothing known, never a reason to quit
    };

    /// `directory`: private to the user (runtimeDirectory()); `key`: see displayKey().
    SingleInstance(const QString& directory, const QString& key, QObject* parent = nullptr);
    ~SingleInstance() override;
    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;
    SingleInstance(SingleInstance&&) = delete;
    SingleInstance& operator=(SingleInstance&&) = delete;

    [[nodiscard]] State state() const { return m_state; }
    /// Asks the running instance to show its window; false when it cannot be reached.
    [[nodiscard]] bool activateRunning() const;

signals:
    /// Primary: another launch asked for the window (once for several pending requests).
    void activationRequested();

private:
    void listen();
    void drain();

    QByteArray m_socketPath;
    State m_state = State::Unavailable;
    int m_lock = -1;
    int m_socket = -1;
};

/// $XDG_RUNTIME_DIR (Qt falls back to a private directory in /tmp).
[[nodiscard]] QString runtimeDirectory();

/// Names the display, as part of a file name: "xcb-_0" for DISPLAY=:0 or :0.0,
/// "wayland-wayland-1", or the platform alone ("offscreen"). One instance per display, so
/// another session (or a test server) of the same user has its own.
[[nodiscard]] QString displayKey(const QString& platform, const QByteArray& display,
                                 const QByteArray& waylandDisplay);

} // namespace qk::app
