// LocalPipe outside Windows: a Unix-domain socket, mode 0600, in the user's runtime directory; watched by
// QSocketNotifier (QtCore).

#include "localpipe.hpp"

#include <QDir>
#include <QFile>
#include <QSocketNotifier>

#include <algorithm>
#include <cerrno>
#include <optional>
#include <system_error>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace LocalPipe {
namespace {

//! How much one read takes.
constexpr int k_buffer = 64 * 1024;
//! Owner read and write, nobody else.
constexpr mode_t k_userOnly = S_IRUSR | S_IWUSR;

#ifdef MSG_NOSIGNAL
constexpr int k_sendFlags = MSG_NOSIGNAL;   // a reader gone is an error, not a SIGPIPE
#else
constexpr int k_sendFlags = 0;   // macOS: SO_NOSIGPIPE is set on the socket instead
#endif

//! In the user's runtime directory ($XDG_RUNTIME_DIR, user-only by its definition), else the temporary one.
//! None if the path is longer than a socket's address holds: cut short, it would name another file.
std::optional<sockaddr_un> addressOf(const QString& name)
{
    QString dir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (dir.isEmpty())
        dir = QDir::tempPath();
    const QByteArray path = QFile::encodeName(dir + QLatin1Char('/') + name);
    sockaddr_un      a{};
    a.sun_family = AF_UNIX;
    if (path.size() >= qsizetype(sizeof a.sun_path))   // the last byte is the terminating zero
        return std::nullopt;
    std::copy(path.cbegin(), path.cend(), a.sun_path);
    return a;
}

int newSocket()
{
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd >= 0) {
        ::fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
        const int on = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
    }
    return fd;
}

bool sendAll(int fd, const QByteArray& bytes)
{
    qint64 done = 0;
    while (done < bytes.size()) {
        const ssize_t n = ::send(fd, bytes.constData() + done, size_t(bytes.size() - done), k_sendFlags);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        done += n;
    }
    return true;
}

} // namespace

// --- Connection ------------------------------------------------------------------------------------------

struct Connection::Impl
{
    int              fd       = -1;
    QSocketNotifier* notifier = nullptr;
};

Connection::Connection(std::unique_ptr<Impl> impl, QObject* parent)
    : QObject(parent), d(std::move(impl))
{
    d->notifier = new QSocketNotifier(d->fd, QSocketNotifier::Read, this);
    connect(d->notifier, &QSocketNotifier::activated, this, &Connection::readNext);
}

void Connection::readNext()
{
    QByteArray    buffer(k_buffer, Qt::Uninitialized);
    const ssize_t n = ::read(d->fd, buffer.data(), k_buffer);
    if (n < 0 && errno == EINTR)
        return;   // the notifier fires again
    if (n <= 0) {
        d->notifier->setEnabled(false);
        emit closed();
        return;
    }
    emit received(buffer.left(int(n)));
}

void Connection::write(const QByteArray& bytes)
{
    sendAll(d->fd, bytes);
}

qint64 Connection::peerProcess() const
{
#if defined(SO_PEERCRED)   // Linux
    ucred     peer{};
    socklen_t size = sizeof peer;
    return ::getsockopt(d->fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) == 0 ? qint64(peer.pid) : 0;
#elif defined(LOCAL_PEERPID)   // macOS
    pid_t     pid  = 0;
    socklen_t size = sizeof pid;
    return ::getsockopt(d->fd, SOL_LOCAL, LOCAL_PEERPID, &pid, &size) == 0 ? qint64(pid) : 0;
#else
    return 0;
#endif
}

Connection::~Connection()
{
    d->notifier->setEnabled(false);
    ::close(d->fd);
}

// --- Listener --------------------------------------------------------------------------------------------

struct Listener::Impl
{
    int              fd = -1;
    sockaddr_un      address{};
    QSocketNotifier* notifier = nullptr;
};

Listener::Listener(QObject* parent)
    : QObject(parent), d(std::make_unique<Impl>())
{
}

bool Listener::listen(const QString& name, QString& error)
{
    const std::optional<sockaddr_un> address = addressOf(name);
    if (!address) {
        error = QStringLiteral("the path of the socket is too long (see XDG_RUNTIME_DIR)");
        return false;
    }
    d->address = *address;

    // A socket file someone answers on is theirs; one nobody answers on was left by a crash, and goes.
    const int probe = newSocket();
    if (::connect(probe, reinterpret_cast<const sockaddr*>(&d->address), sizeof d->address) == 0) {
        ::close(probe);
        error = QStringLiteral("another program already listens under this name (another Platemaker?)");
        return false;
    }
    ::close(probe);
    ::unlink(d->address.sun_path);

    d->fd                = newSocket();
    const mode_t umaskWas = ::umask(S_IRWXG | S_IRWXO);   // created 0600, never briefly wider
    const bool   bound    = ::bind(d->fd, reinterpret_cast<const sockaddr*>(&d->address), sizeof d->address) == 0;
    ::umask(umaskWas);
    if (!bound || ::chmod(d->address.sun_path, k_userOnly) != 0 || ::listen(d->fd, SOMAXCONN) != 0) {
        error = QString::fromLocal8Bit(std::generic_category().message(errno));
        ::close(d->fd);
        d->fd = -1;
        return false;
    }
    d->notifier = new QSocketNotifier(d->fd, QSocketNotifier::Read, this);
    connect(d->notifier, &QSocketNotifier::activated, this, &Listener::acceptNext);
    return true;
}

void Listener::acceptNext()
{
    const int fd = ::accept(d->fd, nullptr, nullptr);
    if (fd < 0)
        return;
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    auto impl = std::make_unique<Connection::Impl>();
    impl->fd  = fd;
    emit accepted(new Connection(std::move(impl), this));
}

Listener::~Listener()
{
    if (d->fd >= 0) {
        d->notifier->setEnabled(false);
        ::close(d->fd);
        ::unlink(d->address.sun_path);
    }
}

// --- Client ----------------------------------------------------------------------------------------------

struct Client::Impl
{
    int fd = -1;
};

Client::Client()
    : d(std::make_unique<Impl>())
{
}

Client::~Client()
{
    close();
}

bool Client::connect(const QString& name, int /*timeoutMs: a listening socket accepts at once*/)
{
    const std::optional<sockaddr_un> address = addressOf(name);
    if (!address)
        return false;
    d->fd = newSocket();
    if (::connect(d->fd, reinterpret_cast<const sockaddr*>(&*address), sizeof *address) != 0) {
        ::close(d->fd);
        d->fd = -1;
        return false;
    }
    m_open = true;
    return true;
}

bool Client::write(const QByteArray& bytes)
{
    return m_open && sendAll(d->fd, bytes);
}

QByteArray Client::read()
{
    QByteArray buffer(k_buffer, Qt::Uninitialized);
    for (;;) {
        if (!m_open)
            return {};
        const ssize_t n = ::read(d->fd, buffer.data(), k_buffer);
        if (n < 0 && errno == EINTR)
            continue;
        return n > 0 ? buffer.left(int(n)) : QByteArray();
    }
}

void Client::interrupt()
{
    if (m_open)
        ::shutdown(d->fd, SHUT_RDWR);   // a blocked read returns 0
}

void Client::close()
{
    if (d->fd >= 0)
        ::close(d->fd);
    d->fd  = -1;
    m_open = false;
}

} // namespace LocalPipe
