/**
 * \file widgets/resourcesdialog/resourcesdialog.hpp
 * \brief *Help → Resources…*: what Platemaker carries that is of use outside of it, to be saved.
 */
#pragma once

#include <QByteArray>
#include <QDialog>
#include <QList>
#include <QString>

#include <functional>

/**
 * \brief A tab for each subject, and on it each resource with what it is for and a *Save…* of its own.
 *
 * Resources with a picture stand side by side, to be compared; the others under one another.
 *
 * What there is, is its opener's to say. One file is saved under a name the person chooses; several, which need each other,
 * into a folder.
 */
class ResourcesDialog : public QDialog
{
    Q_OBJECT
public:
    struct File
    {
        QString                     name;
        std::function<QByteArray()> read;   //!< Its bytes; empty when they are not there.
    };
    struct Resource
    {
        QString     id;      //!< Its button is `save-<id>`.
        QString     title;
        QString     about;   //!< What it is for; links may be in it.
        QList<File> files;
        QString     picture;   //!< Of twice the size it is shown in; empty for none.
    };
    struct Subject
    {
        QString         title;
        QList<Resource> resources;
        QString         about;   //!< Of all of them, under them; links may be in it. Empty for none.
    };

    //! Saving begins in the folder @p folder.
    ResourcesDialog(const QList<Subject>& subjects, const QString& folder, QWidget* parent = nullptr);

signals:
    void saved(const QString& path);   //!< The file, or the folder of several.

private:
    void save(const Resource& resource);

    QString m_folder;   //!< The one saved in last.
};
