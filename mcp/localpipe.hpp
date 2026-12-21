#ifndef LOCALPIPE_HPP
#define LOCALPIPE_HPP

#include <QByteArray>
#include <QByteArrayList>
#include <QObject>
#include <QString>

#include <atomic>
#include <memory>

/**
 * \brief A byte stream between two processes of the same user on the same computer, and nothing more: a named
 *        pipe on Windows, a Unix-domain socket elsewhere. Never a network socket.
 *
 * Written for the AI assistant's bridge instead of Qt Network's QLocalServer, so the application links no
 * network library at all (Qt6Network.dll brings Winsock imports along, a profile antivirus heuristics weigh).
 *
 * - **Only this user:** on Windows the pipe's DACL holds the current user's SID alone; elsewhere the socket file
 *   is mode 0600 in the user's runtime directory.
 * - **Only this computer:** on Windows the pipe rejects remote clients (PIPE_REJECT_REMOTE_CLIENTS); a Unix
 *   socket cannot be reached from another machine.
 * - **One listener per name:** a second one fails rather than share the name (FILE_FLAG_FIRST_PIPE_INSTANCE on
 *   Windows; a live socket is never unlinked elsewhere), so whoever listens first owns it.
 */
namespace LocalPipe {

//! One client, as the listening side sees it: what arrives is signalled on the thread that owns it.
class Connection : public QObject
{
    Q_OBJECT

public:
    ~Connection() override;

    //! Writes @p bytes, waiting until the other side has room for them all.
    void write(const QByteArray& bytes);

    //! The process on the other side, as the system says; 0 where it cannot tell.
    [[nodiscard]] qint64 peerProcess() const;

signals:
    void received(const QByteArray& bytes);
    //! The other side is gone; nothing more will be received. Delete it (later) after this.
    void closed();

private:
    friend class Listener;
    struct Impl;
    explicit Connection(std::unique_ptr<Impl> impl, QObject* parent);
    void readNext();
    std::unique_ptr<Impl> d;
};

//! The listening side, driven by the event loop of the thread that owns it.
class Listener : public QObject
{
    Q_OBJECT

public:
    explicit Listener(QObject* parent = nullptr);
    ~Listener() override;   //!< Stops listening; the connections are its children and close with it.

    //! Starts listening under @p name; on failure, says why in @p error.
    bool listen(const QString& name, QString& error);

signals:
    //! A client connected; the connection is a child of this listener.
    void accepted(LocalPipe::Connection* connection);

private:
    void acceptNext();
    struct Impl;
    std::unique_ptr<Impl> d;
};

/**
 * \brief The connecting side, blocking: for a process with no event loop (the bridge).
 *
 * One thread reads and one writes; interrupt() may be called from any thread to make a blocked read() return.
 * close() belongs to the reading thread.
 */
class Client
{
public:
    Client();
    ~Client();
    Client(const Client&)            = delete;
    Client& operator=(const Client&) = delete;

    //! Connects to the listener named @p name, waiting at most @p timeoutMs for it to accept.
    bool connect(const QString& name, int timeoutMs);
    [[nodiscard]] bool isOpen() const { return m_open; }

    bool write(const QByteArray& bytes);
    //! What arrives next, waiting for it; empty once the other side is gone or interrupt() was called.
    [[nodiscard]] QByteArray read();
    void interrupt();
    void close();

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    std::atomic<bool>     m_open{false};
};

/**
 * \brief Takes the complete lines off the front of @p pending, each without its line break (and without a
 *        `\r` before it); what follows the last break stays in @p pending. Empty lines are dropped.
 */
[[nodiscard]] inline QByteArrayList takeLines(QByteArray& pending)
{
    QByteArrayList lines;
    qsizetype      start = 0;
    for (qsizetype end = pending.indexOf('\n'); end >= 0; end = pending.indexOf('\n', start)) {
        const QByteArray line = pending.mid(start, end - start).trimmed();
        if (!line.isEmpty())
            lines << line;
        start = end + 1;
    }
    pending.remove(0, start);
    return lines;
}

} // namespace LocalPipe

#endif // LOCALPIPE_HPP
