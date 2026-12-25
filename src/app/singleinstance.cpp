// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/singleinstance.h"

#include <QFile>
#include <QSocketNotifier>
#include <QStandardPaths>

#include <algorithm>
#include <array>
#include <cerrno>
#include <optional>
#include <span>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace qk::app {

namespace {

/// The address of `path`, or std::nullopt when it is too long for a socket.
std::optional<sockaddr_un> addressOf(const QByteArray& path)
{
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const std::span<char> out(address.sun_path);
    if (static_cast<std::size_t>(path.size()) >= out.size()) {
        return std::nullopt;
    }
    std::ranges::copy(path, out.begin());
    return address;
}

const sockaddr* asSockaddr(const sockaddr_un& address)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the sockets API
    return reinterpret_cast<const sockaddr*>(&address);
}

int openSocket()
{
    return ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
}

} // namespace

SingleInstance::SingleInstance(const QString& directory, const QString& key, QObject* parent)
    : QObject(parent)
{
    const QString base = directory + QStringLiteral("/qkrellm-") + key;
    m_socketPath = QFile::encodeName(base + QStringLiteral(".sock"));
    // Sticky: the XDG base directory specification's mark for "not to be cleaned up". The
    // file stays after exit: removing a lock file races with another launch opening it.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): open()
    m_lock = ::open(QFile::encodeName(base + QStringLiteral(".lock")).constData(),
                    O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, S_IRUSR | S_IWUSR | S_ISVTX);
    if (m_lock < 0) {
        return;
    }
    if (::flock(m_lock, LOCK_EX | LOCK_NB) == 0) {
        m_state = State::Primary;
        listen();
        return;
    }
    if (errno == EWOULDBLOCK) {
        m_state = State::AlreadyRunning;
    }
    ::close(m_lock);
    m_lock = -1;
}

SingleInstance::~SingleInstance()
{
    if (m_socket >= 0) {
        ::close(m_socket);
        ::unlink(m_socketPath.constData()); // before the lock goes: still ours
    }
    if (m_lock >= 0) {
        ::close(m_lock);
    }
}

void SingleInstance::listen()
{
    const auto address = addressOf(m_socketPath);
    if (!address) {
        return; // the lock works without it; the window is just not raised
    }
    const int fd = openSocket();
    if (fd < 0) {
        return;
    }
    ::unlink(m_socketPath.constData()); // left by a crash: we hold the lock
    if (::bind(fd, asSockaddr(*address), sizeof(*address)) != 0) {
        ::close(fd);
        return;
    }
    m_socket = fd;
    const auto* notifier = new QSocketNotifier(m_socket, QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, &SingleInstance::drain);
}

void SingleInstance::drain()
{
    std::array<char, 16> data{};
    bool any = false;
    while (::recv(m_socket, data.data(), data.size(), 0) >= 0) {
        any = true;
    }
    if (any) {
        emit activationRequested();
    }
}

bool SingleInstance::activateRunning() const
{
    const auto address = addressOf(m_socketPath);
    if (!address) {
        return false;
    }
    const int fd = openSocket();
    if (fd < 0) {
        return false;
    }
    constexpr char kShow = 1;
    // EAGAIN: its queue is full of the same request, so it will show the window anyway.
    const bool sent =
        ::sendto(fd, &kShow, sizeof(kShow), 0, asSockaddr(*address), sizeof(*address)) >= 0 ||
        errno == EAGAIN;
    ::close(fd);
    return sent;
}

QString runtimeDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
}

QString displayKey(const QString& platform, const QByteArray& display,
                   const QByteArray& waylandDisplay)
{
    QString key = platform;
    if (platform == u"xcb") {
        // "host:display.screen": the screen is part of the same display.
        const qsizetype dot =
            display.indexOf('.', std::max<qsizetype>(display.lastIndexOf(':'), 0));
        key += u'-' + QString::fromUtf8(dot < 0 ? display : display.left(dot));
    } else if (platform.startsWith(u"wayland")) {
        key += u'-' + QString::fromUtf8(waylandDisplay);
    }
    for (QChar& c : key) {
        const char16_t u = c.unicode();
        const bool safe = (u >= u'a' && u <= u'z') || (u >= u'A' && u <= u'Z') ||
                          (u >= u'0' && u <= u'9') || u == u'-' || u == u'.';
        if (!safe) {
            c = u'_';
        }
    }
    return key;
}

} // namespace qk::app
