#pragma once

#include "scriptfile.hpp"
#include "stripdiff.hpp"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>
#include <utility>

namespace Script {

//! @p name with each character no file name can hold written `_`.
[[nodiscard]] QString fileSafe(QString name);

//! `<workspace folder>/scripts`, where every project's script lives.
[[nodiscard]] QString scriptsDir(const QString& workspacePath);

/**
 * \brief A project's script file name: `<name> [<uid>].pmscript.xml`. The name is for the author, the uid for the
 *        app: two projects never share a file, and a rename finds the old one by its uid. A character no file name
 *        can hold is written `_`.
 */
[[nodiscard]] QString fileName(const QString& projectName, const QString& projectUid);

//! The name a copy of a project's script is offered under, outside the workspace: `<name>.pmscript.xml`, written as
//! fileName() writes the name.
[[nodiscard]] QString exportName(const QString& projectName);

/**
 * \brief Every project's script: as the app holds it, and as it was last read from or written to its file.
 *
 * A project with no file has no script. Saving writes a script whose text, labels (labelled(): the chapter's name,
 * the pages' numbers and files) or file name changed, so a file whose text and labels are current is left as it
 * is; a file under a project's old name is removed once the new one is written.
 *
 * A file that is no script (read() gives an error) is not read: the script read from it before is kept, and the file
 * is left as it is until the author changes the script here; then it is first kept beside as a copy.
 */
class Store
{
public:
    //! A project, as its script's file needs it.
    struct Project
    {
        QString     uid;
        QString     name;
        Strip       strip;   //!< Its pages, for the labels; its words are not needed.
        QStringList files;   //!< Each page's file name.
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
     * \brief Writes each of @p projects' script whose text, labels or file name changed, labelled; removes the file
     *        under an old name. @return The files that could not be written.
     */
    QStringList save(const QString& workspacePath, const QList<Project>& projects);

    //! A script's file: its name in the scripts folder, and its bytes.
    struct File
    {
        QString    name;
        QByteArray bytes;
    };
    //! @p project's script as save() would leave its file, changes not saved yet in it; nothing for one with no script.
    [[nodiscard]] std::optional<File> fileOf(const Project& project) const;

    //! Whether a script differs from what its file holds, its labels aside: they are written at a save, never edited.
    [[nodiscard]] bool modified() const;

    //! Whether the project @p uid has a script: one on disk, or one the author made. Undoing its making leaves none.
    [[nodiscard]] bool has(const QString& uid) const
    {
        const auto it = m_scripts.constFind(uid);
        return it != m_scripts.cend() && (!it->document.pages.isEmpty() || !it->file.isEmpty());
    }
    [[nodiscard]] Document document(const QString& uid) const { return m_scripts.value(uid).document; }
    //! Without how tall the drawn pages are (Page::drawn): that is asked anew by whoever shows it.
    void                   setDocument(const QString& uid, const Document& document)
    {
        Document& kept = m_scripts[uid].document = document;
        for (Page& page : kept.pages)
            page.drawn.reset();
    }

    //! The file of the project @p uid's script, under @p workspacePath; empty when it has none on disk.
    [[nodiscard]] QString pathOf(const QString& workspacePath, const QString& uid) const;

    //! What @p bytes, found in the project @p uid's file, mean.
    [[nodiscard]] OnDisk onDisk(const QString& uid, const QByteArray& bytes) const;

    //! @p bytes, found in the project @p uid's file @p file (a name in the scripts folder), as its script; bytes that
    //! are no script leave the script as it was (see error()).
    void reload(const QString& uid, const QString& file, const QByteArray& bytes);

    //! Why the project @p uid's file, as last found, is no script, and at which line; an empty reason when it is one.
    [[nodiscard]] std::pair<QString, int> error(const QString& uid) const
    {
        const Entry e = m_scripts.value(uid);
        return {e.error, e.errorLine};
    }

    //! What is on disk is @p bytes, while the app keeps its own script (the author kept theirs in a conflict).
    void acknowledge(const QString& uid, const QByteArray& bytes) { m_scripts[uid].onDisk = bytes; }

private:
    struct Entry
    {
        Document   document;
        Document   saved;    //!< The document its file holds: what was read or written last.
        QByteArray onDisk;   //!< Its file's bytes then, to tell our own write from another's.
        QString    file;     //!< Its file's name in the scripts folder; empty when never on disk.
        QString    error;    //!< Why onDisk is no script; empty when it is one.
        int        errorLine = 0;
    };

    //! Whether @p entry's script was changed since its file was read or written, its labels aside.
    [[nodiscard]] static bool edited(const Entry& entry);

    QHash<QString, Entry> m_scripts;   //!< By project uid.
};

/**
 * \brief The file of the project @p uid in @p dir: the one named for its uid, preferring @p preferred when several
 *        are; empty when there is none. A copy written beside it (`… [uid] (…).pmscript.xml`) is not it.
 */
[[nodiscard]] QString findFile(const QString& dir, const QString& uid, const QString& preferred = {});

//! A copy's name for @p file, at @p stamp: `<file's name without .pmscript.xml> (<stamp>).pmscript.xml`.
[[nodiscard]] QString copyName(const QString& file, const QString& stamp);

//! @p bytes beside @p file in @p dir, as a copy stamped now. @return The copy's path; empty when it was not written.
QString writeCopy(const QString& dir, const QString& file, const QByteArray& bytes);

}  // namespace Script
