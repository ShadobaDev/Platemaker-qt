#include "scriptstore.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace Script {

namespace {

const QString k_scriptsFolder(QStringLiteral("scripts"));
const QString k_extension(QStringLiteral(".pmscript.txt"));

//! What ends the name of the project @p uid's file.
QString endingOf(const QString& uid)
{
    return QStringLiteral(" [") + uid + QStringLiteral("]") + k_extension;
}

//! @p name with each character no file name can hold written `_`.
QString sanitized(QString name)
{
    // Windows' reserved characters, and the control characters no file system takes.
    static const QString k_reserved(QStringLiteral("<>:\"/\\|?*"));
    for (QChar& c : name)
        if (c.unicode() < u' ' || k_reserved.contains(c))
            c = u'_';
    return name;
}

}  // namespace

QString scriptsDir(const QString& workspacePath)
{
    return QDir(QFileInfo(workspacePath).absolutePath()).filePath(k_scriptsFolder);
}

QString fileName(const QString& projectName, const QString& projectUid)
{
    return sanitized(projectName) + endingOf(projectUid);
}

QString exportName(const QString& projectName)
{
    return sanitized(projectName) + k_extension;
}

QString findFile(const QString& dir, const QString& uid, const QString& preferred)
{
    // Listed and matched by hand: a uid's brackets would read as a wildcard's.
    QString found;
    for (const QString& name : QDir(dir).entryList({QStringLiteral("*") + k_extension}, QDir::Files, QDir::Name)) {
        if (!name.endsWith(endingOf(uid)))
            continue;
        if (name == preferred)
            return name;
        if (found.isEmpty())
            found = name;
    }
    return found;
}

QString copyName(const QString& file, const QString& stamp)
{
    return file.chopped(k_extension.size()) + QStringLiteral(" (") + stamp + QStringLiteral(")") + k_extension;
}

QStringList Store::load(const QString& workspacePath, const QList<Project>& projects)
{
    const QDir  dir(scriptsDir(workspacePath));
    QStringList failed;
    for (const Project& p : projects) {
        const QString file = findFile(dir.path(), p.uid, fileName(p.name, p.uid));
        if (file.isEmpty())
            continue;
        QFile f(dir.filePath(file));
        if (!f.open(QIODevice::ReadOnly)) {
            failed << f.fileName();
            continue;
        }
        reload(p.uid, file, f.readAll());
    }
    return failed;
}

QStringList Store::save(const QString& workspacePath, const QList<Project>& projects)
{
    const QDir  dir(scriptsDir(workspacePath));
    QStringList failed;
    for (const Project& p : projects) {
        const auto it = m_scripts.find(p.uid);
        if (it == m_scripts.end())
            continue;
        const QString target = fileName(p.name, p.uid);
        if (it->document == it->saved && (target == it->file || it->file.isEmpty()))
            continue;   // an untouched file stays as its author wrote it; nothing written is not made empty
        const QByteArray bytes = write(it->document);
        QSaveFile f(dir.filePath(target));
        if (!dir.mkpath(QStringLiteral(".")) || !f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size()
            || !f.commit()) {
            failed << f.fileName();
            continue;
        }
        // Compared without case: on Windows a name changed only in case is the same file, already written.
        if (!it->file.isEmpty() && it->file.compare(target, Qt::CaseInsensitive) != 0)
            QFile::remove(dir.filePath(it->file));
        it->onDisk = bytes;
        it->saved  = it->document;
        it->file   = target;
    }
    return failed;
}

bool Store::modified() const
{
    for (const Entry& e : m_scripts)
        if (!(e.document == e.saved))
            return true;
    return false;
}

QString Store::pathOf(const QString& workspacePath, const QString& uid) const
{
    const QString file = m_scripts.value(uid).file;
    return file.isEmpty() ? QString() : QDir(scriptsDir(workspacePath)).filePath(file);
}

Store::OnDisk Store::onDisk(const QString& uid, const QByteArray& bytes) const
{
    const Entry e = m_scripts.value(uid);
    if (bytes == e.onDisk)
        return OnDisk::Same;
    return e.document == e.saved ? OnDisk::Reload : OnDisk::Conflict;
}

void Store::reload(const QString& uid, const QString& file, const QByteArray& bytes)
{
    Entry& e   = m_scripts[uid];
    e.document = read(bytes).document;
    e.saved    = e.document;
    e.onDisk   = bytes;
    e.file     = file;
}

}  // namespace Script
