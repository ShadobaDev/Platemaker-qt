#pragma once

#include "scriptfile.hpp"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace Script {

//! `<workspace folder>/scripts`, where every project's script lives.
[[nodiscard]] QString scriptsDir(const QString& workspacePath);

/**
 * \brief A project's script file name: `<name> [<uid>].pmscript.txt`. The name is for the author, the uid for the
 *        app: two projects never share a file, and a rename finds the old one by its uid. A character no file name
 *        can hold is written `_`.
 */
[[nodiscard]] QString fileName(const QString& projectName, const QString& projectUid);

//! The name a copy of a project's script is offered under, outside the workspace: `<name>.pmscript.txt`, written as
//! fileName() writes the name.
[[nodiscard]] QString exportName(const QString& projectName);

/**
 * \brief Every project's script: as the app holds it, and as it was last read from or written to its file.
 *
 * A project with no file has no script. Saving writes only a script whose text or file name changed, so a save
 * leaves an untouched file as it is; a file under a project's old name is removed once the new one is written.
 */
class Store
{
public:
    //! A project, as its script's file needs it.
    struct Project
    {
        QString uid;
        QString name;
    };

    //! What a change of a script's file on disk means.
    enum class OnDisk {
        Same,       //!< It holds what was last read or written (our own save, or a change reported twice).
        Reload,     //!< Something else changed it, and the app has no unsaved edit of the script: read it again.
        Conflict,   //!< Something else changed it while the app has unsaved edits: the author chooses.
    };

    void clear() { m_scripts.clear(); }

    /**
     * \brief Reads each of @p projects' script from @p workspacePath's scripts folder: the file whose name ends in
     *        its uid. @return The files that could not be read.
     */
    QStringList load(const QString& workspacePath, const QList<Project>& projects);

    /**
     * \brief Writes each of @p projects' script whose text or file name changed; removes the file under an old name.
     *        @return The files that could not be written.
     */
    QStringList save(const QString& workspacePath, const QList<Project>& projects);

    //! Whether a script differs from what its file holds.
    [[nodiscard]] bool modified() const;

    //! Whether the project @p uid has a script: one on disk, or one the author made. Undoing its making leaves none.
    [[nodiscard]] bool has(const QString& uid) const
    {
        const auto it = m_scripts.constFind(uid);
        return it != m_scripts.cend() && (!it->document.pages.isEmpty() || !it->file.isEmpty());
    }
    [[nodiscard]] Document document(const QString& uid) const { return m_scripts.value(uid).document; }
    void                   setDocument(const QString& uid, const Document& document) { m_scripts[uid].document = document; }

    //! The file of the project @p uid's script, under @p workspacePath; empty when it has none on disk.
    [[nodiscard]] QString pathOf(const QString& workspacePath, const QString& uid) const;

    //! What @p bytes, found in the project @p uid's file, mean.
    [[nodiscard]] OnDisk onDisk(const QString& uid, const QByteArray& bytes) const;

    //! @p bytes, found in the project @p uid's file @p file (a name in the scripts folder), as its script.
    void reload(const QString& uid, const QString& file, const QByteArray& bytes);

    //! What is on disk is @p bytes, while the app keeps its own script (the author kept theirs in a conflict).
    void acknowledge(const QString& uid, const QByteArray& bytes) { m_scripts[uid].onDisk = bytes; }

private:
    struct Entry
    {
        Document   document;
        Document   saved;    //!< The document its file holds: what was read or written last.
        QByteArray onDisk;   //!< Its file's bytes then, to tell our own write from another's.
        QString    file;     //!< Its file's name in the scripts folder; empty when never on disk.
    };

    QHash<QString, Entry> m_scripts;   //!< By project uid.
};

/**
 * \brief The file of the project @p uid in @p dir: the one named for its uid, preferring @p preferred when several
 *        are; empty when there is none. A copy written beside it (`… [uid] (…).pmscript.txt`) is not it.
 */
[[nodiscard]] QString findFile(const QString& dir, const QString& uid, const QString& preferred = {});

//! A copy's name for @p file, at @p stamp: `<file's name without .pmscript.txt> (<stamp>).pmscript.txt`.
[[nodiscard]] QString copyName(const QString& file, const QString& stamp);

}  // namespace Script
