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
    [[nodiscard]] QStringList files() const { return filesIn(m_folder); }   //!< By name.
    [[nodiscard]] static QStringList filesIn(const QString& folder);

    struct Shown
    {
        QImage      image;     //!< The newest there is, of another size or an older file while the right one is drawn; or null.
        QRectF      part;      //!< Where it lies on the strip, from the frame's corner: the frame, but while that is being resized.
        QString     problem;   //!< Why the file cannot be shown.
        QStringList missing;   //!< What the scene says of things the file does not have, as `door@ajar`.
    };
    //! @p panel's scene in its frame and in @p colours, @p width pixels wide on the screen; 0: what is known of it, nothing is drawn for that.
    [[nodiscard]] Shown shown(const Script::Text& panel, const Storyboard::Colours& colours, int width);

    using Model = std::shared_ptr<const glbsketch::Scene>;
    struct Read
    {
        Model   model;     //!< Null while it is read, or when it cannot be.
        QString problem;
    };
    //! The scene @p name itself, for one who draws it: changed() tells when it is there.
    [[nodiscard]] Read model(const QString& name);
    //! The scene @p name itself, read now if it is not there yet or its file is another: the window waits for it.
    [[nodiscard]] Read readNow(const QString& name);
    //! Makes the thing @p thing of the scene @p name a @p mark, or none any more, in its file. @return Why it could not; empty when it did.
    [[nodiscard]] QString setMark(const QString& name, const QString& thing, Storyboard::Mark mark, bool is);
    //! The scene in the file @p path, called @p name in what is said of it. Reads it now, from any thread.
    [[nodiscard]] static Read readFile(const QString& path, const QString& name);
    //! What is said of a scene @p name there is no file of.
    [[nodiscard]] static QString notThere(const QString& name);

signals:
    void changed();        //!< A picture is drawn, or the files are not what they were.
    void filesChanged();   //!< The files are not what they were.

private:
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
        QString     shot;          //!< What it shows, wherever that lies:
        QRectF      area;          //!< there, and
        QSizeF      frame;         //!< through this frame.
        quint64     used = 0;
    };
    struct Job
    {
        QString       key, name, path;
        int           width = 0, version = 0;   //!< No width: the file is read, nothing is drawn.
        Model         model;
        Script::Scene scene;
        QRectF        area;
        QSizeF        frame;
        Storyboard::Colours colours;
    };
    struct Drawn
    {
        Model       model;
        QString     problem;
        QImage      image;
        QStringList missing;
    };

    [[nodiscard]] static Drawn draw(const Job& job, const std::stop_token& stop);   //!< On the worker.
    //! What is known of @p name, watched from now on; null, and why in @p problem, when it cannot be shown.
    [[nodiscard]] File*        known(const QString& name, QString& problem);
    void                       ask(const Job& job);   //!< Before all others, unless it is being done.
    void                       next();
    void                       take(const Job& job, const Drawn& drawn);
    void                       keep(const QString& name, File& file, const Read& read);   //!< For those that wait for it too.
    void                       look();    //!< Which files changed.
    void                       forget();  //!< What was not used for the longest, past the limits.

    QString                 m_folder;
    QHash<QString, File>    m_files;      //!< Those asked for, by name.
    QHash<QString, Picture> m_pictures;
    QList<Job>              m_jobs;       //!< The next one last.
    QString                 m_now;        //!< The key of the one being done; empty: none is.
    QString                 m_reading;    //!< The scene it reads first; empty: that was there.
    quint64                 m_clock   = 0;
    QFileSystemWatcher      m_watcher;
    QTimer                  m_settle;     //!< A file is written in many steps: it is looked at once they pause.
    std::stop_source        m_stop;
    QThreadPool             m_pool;
};
