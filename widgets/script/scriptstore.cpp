#include "scriptstore.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <algorithm>
#include <initializer_list>

namespace Script {

namespace {

const QString k_scriptsFolder(QStringLiteral("scripts"));
const QString k_extension(QStringLiteral(".pmscript.xml"));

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

//! @p document without the labels labelled() writes: what a save does not take from the author.
Document unlabelled(Document document)
{
    const auto drop = [](Entries& entries, std::initializer_list<QLatin1StringView> keys) {
        entries.removeIf([&](const Entry& e) {
            return e.kind == Entry::Kind::Pair && std::any_of(keys.begin(), keys.end(), [&](QLatin1StringView k) {
                       return e.key.compare(k, Qt::CaseInsensitive) == 0;
                   });
        });
    };
    drop(document.chapter, {k_chapter});
    for (Page& page : document.pages)
        drop(page.meta, {k_page, k_file});
    return document;
}

}  // namespace

bool Store::edited(const Entry& entry)
{
    return !(unlabelled(entry.document) == unlabelled(entry.saved));
}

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

QString writeCopy(const QString& dir, const QString& file, const QByteArray& bytes)
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH-mm-ss"));
    QSaveFile     copy(QDir(dir).filePath(copyName(file, stamp)));
    if (!copy.open(QIODevice::WriteOnly) || copy.write(bytes) != bytes.size() || !copy.commit())
        return {};
    return copy.fileName();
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
        if (it == m_scripts.end() || !has(p.uid))
            continue;   // no script: nothing is written, and nothing written is made empty
        if (!it->error.isEmpty() && !edited(*it))
            continue;   // a file that is no script is the author's to mend, until they change the script here
        const QString  target = fileName(p.name, p.uid);
        const Document shown  = labelled(it->document, p.strip, p.name, p.files);
        if (shown == it->saved && target == it->file)
            continue;   // a file whose text and labels are current stays as its author wrote it
        const QByteArray bytes = write(shown);
        QSaveFile f(dir.filePath(target));
        if (!dir.mkpath(QStringLiteral("."))
            || (!it->error.isEmpty() && writeCopy(dir.path(), it->file, it->onDisk).isEmpty())
            || !f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
            failed << f.fileName();
            continue;
        }
        // Compared without case: on Windows a name changed only in case is the same file, already written.
        if (!it->file.isEmpty() && it->file.compare(target, Qt::CaseInsensitive) != 0)
            QFile::remove(dir.filePath(it->file));
        it->onDisk   = bytes;
        it->document = shown;   // the labels it now has, so the next save finds them current
        it->saved    = shown;
        it->file     = target;
        it->error.clear();
        it->errorLine = 0;
    }
    return failed;
}

std::optional<Store::File> Store::fileOf(const Project& project) const
{
    const auto it = m_scripts.constFind(project.uid);
    if (it == m_scripts.cend() || !has(project.uid))
        return std::nullopt;
    if (!it->error.isEmpty() && !edited(*it))
        return File{it->file, it->onDisk};   // no script to read, but the author's file all the same
    const Document shown = labelled(it->document, project.strip, project.name, project.files);
    return File{fileName(project.name, project.uid), shown == it->saved ? it->onDisk : write(shown)};
}

bool Store::modified() const
{
    return std::any_of(m_scripts.cbegin(), m_scripts.cend(), [](const Entry& e) { return edited(e); });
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
    return edited(e) ? OnDisk::Conflict : OnDisk::Reload;
}

void Store::reload(const QString& uid, const QString& file, const QByteArray& bytes)
{
    Entry&        e       = m_scripts[uid];
    const Reading reading = read(bytes);
    e.onDisk              = bytes;
    e.file                = file;
    e.error               = reading.error;
    e.errorLine           = reading.errorLine;
    if (e.error.isEmpty()) {
        e.document = reading.document;
        e.saved    = e.document;
    }
}

}  // namespace Script
