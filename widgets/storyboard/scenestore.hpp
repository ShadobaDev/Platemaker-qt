/**
 * \file widgets/storyboard/scenestore.hpp
 * \brief The workspace's 3D scenes and their pictures, read and drawn on a worker.
 */
#pragma once

#include "sceneview.hpp"

#include <QFileSystemWatcher>
#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>

#include <memory>
#include <stop_token>

/**
 * \brief Gives a panel the picture of its scene, or tells why there is none.
 *
 * Asked while the storyboard is painted, it answers at once with what it has, draws the rest on a worker, the last asked for
 * first, and says so with changed(). A file written over (a scene exported again) is read again by itself. Used from the
 * window's thread only.
 */
class SceneStore : public QObject
{
    Q_OBJECT
public:
    explicit SceneStore(QObject* parent = nullptr);
    ~SceneStore() override;   //!< Waits for the worker.

    //! The scenes are the GLB files in @p folder (empty: there is none).
    void setFolder(const QString& folder);
    [[nodiscard]] QString     folder() const { return m_folder; }
    [[nodiscard]] QStringList files() const;   //!< By name.

    struct Shown
    {
        QImage      image;     //!< The newest there is, of another size or an older file while the right one is drawn; or null.
        QString     problem;   //!< Why the file cannot be shown.
        QStringList missing;   //!< What the scene says of things the file does not have, as `door@ajar`.
    };
    //! @p panel's scene in its frame, @p width pixels wide on the screen; 0: what is known of it, nothing is drawn for that.
    [[nodiscard]] Shown shown(const Script::Text& panel, int width);

signals:
    void changed();   //!< A picture is drawn, or the files are not what they were.

private:
    using Model = std::shared_ptr<const glbsketch::Scene>;
    struct File
    {
        int       version = 0;   //!< One more each time it is found changed.
        QString   stamp;         //!< Its time and size.
        QString   problem;       //!< Of the version read last.
        Model     model;
        quint64   used = 0;
    };
    struct Picture
    {
        QImage      image;
        QStringList missing;
        int         version = 0;   //!< The file's it was drawn from.
        quint64     used = 0;
    };
    struct Job
    {
        QString       key, name, path;
        int           width = 0, version = 0;
        Model         model;
        Script::Scene scene;
        QRectF        area;
        QSizeF        frame;
    };
    struct Drawn
    {
        Model       model;
        QString     problem;
        QImage      image;
        QStringList missing;
    };

    [[nodiscard]] static Drawn draw(const Job& job, const std::stop_token& stop);   //!< On the worker.
    [[nodiscard]] QString      pathOf(const QString& name) const;   //!< Empty for one that is not in the folder.
    void                       next();
    void                       take(const Job& job, const Drawn& drawn);
    void                       look();    //!< Which files changed.
    void                       forget();  //!< What was not used for the longest, past the limits.

    QString                 m_folder;
    QHash<QString, File>    m_files;      //!< Those asked for, by name.
    QHash<QString, Picture> m_pictures;
    QList<Job>              m_jobs;       //!< The next one last.
    bool                    m_working = false;
    quint64                 m_clock   = 0;
    QFileSystemWatcher      m_watcher;
    QTimer                  m_settle;     //!< A file is written in many steps: it is looked at once they pause.
    std::stop_source        m_stop;
    QThreadPool             m_pool;
};
