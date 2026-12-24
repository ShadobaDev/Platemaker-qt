// LocalPipe on Windows: a named pipe, overlapped I/O watched by QWinEventNotifier (QtCore).

#include "localpipe.hpp"

#include <QWinEventNotifier>

#include <windows.h>
#include <sddl.h>

#include <string>

namespace LocalPipe {
namespace {

//! The pipe's buffer each way, and how much one read takes.
constexpr DWORD k_buffer = 64 * 1024;

std::wstring pipePath(const QString& name)
{
    return (QStringLiteral("\\\\.\\pipe\\") + name).toStdWString();
}

QString lastError()
{
    return QString::fromStdWString(std::to_wstring(GetLastError())).prepend(QStringLiteral("Windows error "));
}

//! "Only the current user, full access": a DACL holding the process token's user SID and nothing else.
PSECURITY_DESCRIPTOR userOnlyDescriptor()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return nullptr;
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::string buffer(size, '\0');
    LPWSTR      sid        = nullptr;
    PSECURITY_DESCRIPTOR d = nullptr;
    if (GetTokenInformation(token, TokenUser, buffer.data(), size, &size)
        && ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &sid)) {
        // D:P — a protected DACL (nothing inherited); A;;GA;;;<sid> — allow generic-all to that SID.
        const std::wstring sddl = L"D:P(A;;GA;;;" + std::wstring(sid) + L")";
        ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &d, nullptr);
        LocalFree(sid);
    }
    CloseHandle(token);
    return d;
}

//! Waits for an overlapped operation on @p handle to finish; answers the bytes it moved, or -1.
qint64 finish(HANDLE handle, OVERLAPPED& ov, BOOL started)
{
    DWORD moved = 0;
    if (!started && GetLastError() != ERROR_IO_PENDING)
        return -1;
    return GetOverlappedResult(handle, &ov, &moved, TRUE) ? qint64(moved) : -1;
}

//! Writes all of @p bytes through @p handle, opened overlapped.
bool writeAll(HANDLE handle, const QByteArray& bytes)
{
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    qint64 done = 0;
    while (done < bytes.size()) {
        ResetEvent(ov.hEvent);
        const qint64 n = finish(handle, ov,
                                WriteFile(handle, bytes.constData() + done, DWORD(bytes.size() - done), nullptr, &ov));
        if (n <= 0)
            break;
        done += n;
    }
    CloseHandle(ov.hEvent);
    return done == bytes.size();
}

} // namespace

// --- Connection ------------------------------------------------------------------------------------------

struct Connection::Impl
{
    HANDLE             pipe = INVALID_HANDLE_VALUE;
    OVERLAPPED         ov{};
    QWinEventNotifier* notifier = nullptr;
    QByteArray         buffer   = QByteArray(k_buffer, Qt::Uninitialized);
    bool               reading  = false;   //!< A read was started and has not finished.
};

Connection::Connection(std::unique_ptr<Impl> impl, QObject* parent)
    : QObject(parent), d(std::move(impl))
{
    d->ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    d->notifier  = new QWinEventNotifier(d->ov.hEvent, this);
    connect(d->notifier, &QWinEventNotifier::activated, this, [this] {
        DWORD n    = 0;
        d->reading = false;
        if (!GetOverlappedResult(d->pipe, &d->ov, &n, FALSE)) {
            d->notifier->setEnabled(false);
            emit closed();
            return;
        }
        emit received(d->buffer.left(int(n)));
        readNext();
    });
    readNext();
}

void Connection::readNext()
{
    ResetEvent(d->ov.hEvent);
    d->reading = ReadFile(d->pipe, d->buffer.data(), k_buffer, nullptr, &d->ov) || GetLastError() == ERROR_IO_PENDING;
    if (!d->reading) {
        d->notifier->setEnabled(false);
        QMetaObject::invokeMethod(this, &Connection::closed, Qt::QueuedConnection);
    }
    // Started, the read sets the event when it ends, and the notifier takes it from there.
}

void Connection::write(const QByteArray& bytes)
{
    writeAll(d->pipe, bytes);
}

qint64 Connection::peerProcess() const
{
    ULONG pid = 0;
    return GetNamedPipeClientProcessId(d->pipe, &pid) ? qint64(pid) : 0;
}

Connection::~Connection()
{
    d->notifier->setEnabled(false);
    if (d->reading) {
        CancelIoEx(d->pipe, nullptr);
        DWORD n = 0;
        GetOverlappedResult(d->pipe, &d->ov, &n, TRUE);   // the read must end before its buffer goes
    }
    DisconnectNamedPipe(d->pipe);
    CloseHandle(d->pipe);
    CloseHandle(d->ov.hEvent);
}

// --- Listener --------------------------------------------------------------------------------------------

struct Listener::Impl
{
    std::wstring         path;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    HANDLE               pipe       = INVALID_HANDLE_VALUE;   //!< The instance waiting for the next client.
    OVERLAPPED           ov{};
    QWinEventNotifier*   notifier = nullptr;
    bool                 first    = true;
    bool                 early    = false;   //!< The client connected before ConnectNamedPipe was called.
};

Listener::Listener(QObject* parent)
    : QObject(parent), d(std::make_unique<Impl>())
{
}

bool Listener::listen(const QString& name, QString& error)
{
    d->path       = pipePath(name);
    d->descriptor = userOnlyDescriptor();
    if (!d->descriptor) {
        error = QStringLiteral("cannot describe who may connect (%1)").arg(lastError());
        return false;
    }
    d->ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    d->notifier  = new QWinEventNotifier(d->ov.hEvent, this);
    connect(d->notifier, &QWinEventNotifier::activated, this, [this] {
        DWORD n = 0;
        if (d->early || GetOverlappedResult(d->pipe, &d->ov, &n, FALSE)) {
            auto impl  = std::make_unique<Connection::Impl>();
            impl->pipe = d->pipe;
            d->pipe    = INVALID_HANDLE_VALUE;
            emit accepted(new Connection(std::move(impl), this));
        } else {
            CloseHandle(d->pipe);   // a client that came and went before it was accepted
            d->pipe = INVALID_HANDLE_VALUE;
        }
        acceptNext();
    });
    acceptNext();
    if (d->pipe == INVALID_HANDLE_VALUE) {
        error = GetLastError() == ERROR_ACCESS_DENIED
            ? QStringLiteral("another program already listens under this name (another Platemaker?)")
            : lastError();
        return false;
    }
    return true;
}

void Listener::acceptNext()
{
    SECURITY_ATTRIBUTES sa{sizeof sa, d->descriptor, FALSE};
    d->pipe = CreateNamedPipeW(d->path.c_str(),
                               PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (d->first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                               PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                               PIPE_UNLIMITED_INSTANCES, k_buffer, k_buffer, 0, &sa);
    if (d->pipe == INVALID_HANDLE_VALUE)
        return;
    d->first = false;
    ResetEvent(d->ov.hEvent);
    d->early = !ConnectNamedPipe(d->pipe, &d->ov) && GetLastError() == ERROR_PIPE_CONNECTED;
    if (d->early)
        SetEvent(d->ov.hEvent);   // the client was quicker than us: accept it all the same
}

Listener::~Listener()
{
    if (d->notifier)
        d->notifier->setEnabled(false);
    if (d->pipe != INVALID_HANDLE_VALUE) {
        CancelIoEx(d->pipe, nullptr);
        DWORD n = 0;
        GetOverlappedResult(d->pipe, &d->ov, &n, TRUE);
        CloseHandle(d->pipe);
    }
    if (d->ov.hEvent)
        CloseHandle(d->ov.hEvent);
    if (d->descriptor)
        LocalFree(d->descriptor);
}

// --- Client ----------------------------------------------------------------------------------------------

struct Client::Impl
{
    HANDLE pipe = INVALID_HANDLE_VALUE;
    //! Set by interrupt(), and stays set: a read started after it ends at once, where a CancelIoEx() between two
    //! reads would be lost and the next one would wait for ever.
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    ~Impl() { CloseHandle(stop); }
};

Client::Client()
    : d(std::make_unique<Impl>())
{
}

Client::~Client()
{
    close();
}

bool Client::connect(const QString& name, int timeoutMs)
{
    const std::wstring path     = pipePath(name);
    const ULONGLONG    deadline = GetTickCount64() + ULONGLONG(timeoutMs);
    for (;;) {
        // SECURITY_IDENTIFICATION: whoever listens may learn who we are, never act as us.
        d->pipe = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                              FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (d->pipe != INVALID_HANDLE_VALUE)
            break;
        const ULONGLONG now = GetTickCount64();
        if (GetLastError() != ERROR_PIPE_BUSY || now >= deadline
            || !WaitNamedPipeW(path.c_str(), DWORD(deadline - now)))
            return false;
    }
    m_open = true;
    return true;
}

bool Client::write(const QByteArray& bytes)
{
    return m_open && writeAll(d->pipe, bytes);
}

QByteArray Client::read()
{
    if (!m_open)
        return {};
    if (WaitForSingleObject(d->stop, 0) == WAIT_OBJECT_0)
        return {};
    QByteArray buffer(k_buffer, Qt::Uninitialized);
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    qint64 n  = -1;
    if (ReadFile(d->pipe, buffer.data(), k_buffer, nullptr, &ov) || GetLastError() == ERROR_IO_PENDING) {
        const HANDLE ends[] = {ov.hEvent, d->stop};
        if (WaitForMultipleObjects(2, ends, FALSE, INFINITE) != WAIT_OBJECT_0)
            CancelIoEx(d->pipe, &ov);   // interrupted
        DWORD moved = 0;   // the read must end, done or cancelled, before its buffer goes
        n = GetOverlappedResult(d->pipe, &ov, &moved, TRUE) ? qint64(moved) : -1;
    }
    CloseHandle(ov.hEvent);
    return n > 0 ? buffer.left(int(n)) : QByteArray();
}

void Client::interrupt()
{
    SetEvent(d->stop);
}

void Client::close()
{
    if (d->pipe != INVALID_HANDLE_VALUE)
        CloseHandle(d->pipe);
    d->pipe = INVALID_HANDLE_VALUE;
    m_open  = false;
}

} // namespace LocalPipe
