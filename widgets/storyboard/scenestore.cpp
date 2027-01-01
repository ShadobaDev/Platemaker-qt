#include "scenestore.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <algorithm>
#include <array>
#include <exception>

namespace {

//! The widths pictures are drawn at: the next one up is shown a little smaller, so that zooming does not draw them all anew.
constexpr std::array k_widths{320, 640, 1280, 2560};
constexpr int        k_wideEnough = 1280;   //!< One wider is drawn with a ray to a pixel: it takes long, and is mostly shown smaller.

constexpr int       k_settleMs     = 300;
constexpr qsizetype k_mostJobs     = 64;            //!< Asked for and not drawn: the oldest are out of sight by then.
constexpr std::size_t k_mostTriangles = Storyboard::k_sceneLimits.triangles;   //!< Of all the scenes kept: the largest there may be, or several.
constexpr qint64    k_mostPictures = 256LL << 20;   //!< In bytes.

QString stampOf(const QString& path)
{
    const QFileInfo file(path);
    return file.exists() ? QStringLiteral("%1 %2").arg(file.lastModified().toMSecsSinceEpoch()).arg(file.size()) : QString();
}

//! All that decides the picture of @p scene, but its file's bytes and its width.
QString describe(const Script::Scene& scene, const QRectF& area, QSizeF frame, const Storyboard::Colours& colours)
{
    QStringList parts{Storyboard::describe(scene), Storyboard::describe(colours)};
    // Where it lies and how large, but not on which scale: a strip's width more or less is the same picture.
    for (const double v : {area.left(), area.top(), area.width(), area.height(), frame.height()})
        parts << Script::measured(v / frame.width());
    return parts.join(u'\n');
}

QString keyOf(const QString& description, int width)
{
    return QString::number(width) + u'\n' + description;
}

}  // namespace

SceneStore::SceneStore(QObject* parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(1);   // a picture takes all the processor has by itself
    m_settle.setSingleShot(true);
    m_settle.setInterval(k_settleMs);
    connect(&m_settle, &QTimer::timeout, this, &SceneStore::look);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_settle, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_settle, qOverload<>(&QTimer::start));
}

SceneStore::~SceneStore()
{
    m_stop.request_stop();
    m_pool.waitForDone();
}

void SceneStore::setFolder(const QString& folder)
{
    if (folder != m_folder) {
        m_folder = folder;
        m_files.clear();
        m_pictures.clear();
        m_jobs.clear();
        if (const QStringList watched = m_watcher.files() + m_watcher.directories(); !watched.isEmpty())
            m_watcher.removePaths(watched);
    }
    if (!m_folder.isEmpty() && m_watcher.directories().isEmpty() && QFileInfo(m_folder).isDir())
        m_watcher.addPath(m_folder);
}

QStringList SceneStore::filesIn(const QString& folder)
{
    return folder.isEmpty() ? QStringList()
                            : QDir(folder).entryList({QStringLiteral("*.glb")}, QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
}

QString SceneStore::notThere(const QString& name)
{
    return tr("%1 is not in the workspace's scenes folder.").arg(name);
}

SceneStore::File* SceneStore::known(const QString& name, QString& problem)
{
    const QString path = Storyboard::scenePath(m_folder, name), nowhere = notThere(name);
    if (path.isEmpty()) {
        problem = m_folder.isEmpty() ? tr("Save the workspace first: scenes are kept in a folder beside it.") : nowhere;
        return nullptr;
    }
    File& file = m_files[name];
    file.used  = ++m_clock;
    if (file.version == 0) {
        file.version = 1;
        file.stamp   = stampOf(path);
        if (!file.stamp.isEmpty())
            m_watcher.addPath(path);
    }
    problem = file.stamp.isEmpty() ? nowhere : file.problem;
    return problem.isEmpty() ? &file : nullptr;
}

void SceneStore::ask(const Job& job)
{
    if (job.key == m_now)
        return;
    m_jobs.removeIf([&](const Job& other) { return other.key == job.key; });
    m_jobs.append(job);
    if (m_jobs.size() > k_mostJobs)
        m_jobs.removeFirst();
    next();
}

SceneStore::Read SceneStore::model(const QString& name)
{
    Read        out;
    const File* file = known(name, out.problem);
    if (!file)
        return out;
    out.model = file->model;
    if (!out.model)
        ask({QStringLiteral("%1\n%2").arg(file->version).arg(name), name, Storyboard::scenePath(m_folder, name), 0, file->version, {}, {}, {}, {}, {}});
    return out;
}

SceneStore::Read SceneStore::readNow(const QString& name)
{
    if (const auto it = m_files.constFind(name); it != m_files.cend() && it->stamp != stampOf(Storyboard::scenePath(m_folder, name)))
        look();   // written a moment ago: not told of yet
    if (m_reading == name) {
        m_pool.waitForDone();
        QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);   // take() it
    }
    Read  out;
    File* file = known(name, out.problem);
    if (file && !file->model) {
        const Read read = readFile(Storyboard::scenePath(m_folder, name), name);
        keep(name, *file, read);
        out.problem = read.problem;
        out.model   = read.model;
        forget();
    } else if (file) {
        out.model = file->model;
    }
    return out;
}

void SceneStore::keep(const QString& name, File& file, const Read& read)
{
    file.model   = read.model;
    file.problem = read.problem;
    for (Job& waiting : m_jobs)
        if (waiting.name == name && waiting.version == file.version)
            waiting.model = read.model;
}

SceneStore::Shown SceneStore::shown(const Script::Text& panel, const Storyboard::Colours& colours, int width)
{
    const QString name = panel.scene.file();
    Shown         out;
    const File*   file = known(name, out.problem);
    if (!file)
        return out;

    const auto    frame  = Storyboard::frameOf(panel);
    const QRectF  area   = Storyboard::areaOf(panel);
    const QSizeF  size(frame.width, frame.height);
    const QRectF  whole({0.0, 0.0}, size);
    const QString what   = describe(panel.scene, area, size, colours);
    const auto    enough = std::ranges::find_if(k_widths, [width](int w) { return w >= width; });
    const int     wanted = enough == k_widths.end() ? k_widths.back() : *enough;
    const QString key    = keyOf(what, wanted);
    if (const auto it = m_pictures.find(key); it != m_pictures.end() && it->version == file->version) {
        it->used = m_clock;
        return {it->image, whole, {}, it->missing};
    }
    if (width > 0)
        ask({key, name, Storyboard::scenePath(m_folder, name), wanted, file->version, file->model, panel.scene, area, size, colours});

    for (auto w = k_widths.rbegin(); w != k_widths.rend(); ++w)   // meanwhile the largest there is
        if (const auto it = m_pictures.find(keyOf(what, *w)); it != m_pictures.end()) {
            it->used = m_clock;
            return {it->image, whole, {}, it->missing};
        }
    // The frame is being resized, or a colour changed: what it showed last, where that lies behind it now.
    const QString  shot = Storyboard::describe(panel.scene);
    const Picture* last = nullptr;
    for (const Picture& p : std::as_const(m_pictures))
        if (p.shot == shot && (!last || p.used > last->used))
            last = &p;
    if (!last)
        return {};
    const double grown = area.width() / last->area.width();
    return {last->image, {area.topLeft() - last->area.topLeft() * grown, last->frame * grown}, {}, last->missing};
}

void SceneStore::next()
{
    if (!m_now.isEmpty() || m_jobs.isEmpty())
        return;
    const Job job = m_jobs.takeLast();
    m_now         = job.key;
    m_reading     = job.model ? QString() : job.name;
    m_pool.start([this, job, stop = m_stop.get_token()] {
        const Drawn drawn = draw(job, stop);
        QMetaObject::invokeMethod(this, [this, job, drawn] { take(job, drawn); }, Qt::QueuedConnection);
    });
}

SceneStore::Read SceneStore::readFile(const QString& path, const QString& name)
{
    QFile file(path);
    if (path.isEmpty() || !file.exists())
        return {nullptr, notThere(name)};
    if (!file.open(QIODevice::ReadOnly))
        return {nullptr, tr("%1 cannot be read: %2").arg(name, file.errorString())};
    try {
        const QByteArray bytes = file.readAll();
        return {std::make_shared<const glbsketch::Scene>(Storyboard::readScene(bytes)), {}};
    } catch (const glbsketch::SceneError& e) {
        return {nullptr, tr("%1 cannot be shown. %2").arg(name, QString::fromUtf8(e.what()))};
    } catch (const std::exception&) {   // no memory left for it
        return {nullptr, tr("%1 is too large for this computer.").arg(name)};
    }
}

QString SceneStore::setMark(const QString& name, const QString& thing, Storyboard::Mark mark, bool is)
{
    const Read read = readNow(name);
    if (!read.model)
        return read.problem;
    m_pool.waitForDone();   // Windows does not replace a file that is being read
    const QString path = Storyboard::scenePath(m_folder, name);
    QFile         file(path);
    const auto failed = [&](const QString& why) { return tr("%1 cannot be changed: %2").arg(name, why); };
    if (!file.open(QIODevice::ReadOnly))
        return failed(file.errorString());
    try {
        const QByteArray bytes = Storyboard::withMark(file.readAll(), thing, mark, is, read.model.get());
        file.close();
        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit())
            return failed(out.errorString());
    } catch (const std::exception& e) {
        return failed(QString::fromUtf8(e.what()));
    }
    look();
    return {};
}

SceneStore::Drawn SceneStore::draw(const Job& job, const std::stop_token& stop)
{
    Drawn out{job.model, {}, {}, {}};
    if (!out.model) {
        const Read read = readFile(job.path, job.name);
        out.model       = read.model;
        out.problem     = read.problem;
    }
    if (!out.model || job.width == 0)
        return out;
    try {
        const glbsketch::Shot shot = Storyboard::shotOf(job.scene, *out.model, job.area.width() / job.area.height());
        out.image = Storyboard::pictureOf(shot, *out.model, job.area, job.frame, job.width, {.fineness = job.width > k_wideEnough ? 1 : 2, .grid = Storyboard::gridOf(job.scene), .occlusion = Storyboard::occlusionOf(job.scene), .colours = job.colours}, stop);
        out.missing = Storyboard::missingFrom(job.scene, *out.model);
    } catch (const std::exception&) {   // no memory left for it
        out.problem = tr("%1 is too large for this computer.").arg(job.name);
    }
    return out;
}

void SceneStore::take(const Job& job, const Drawn& drawn)
{
    m_now.clear();
    m_reading.clear();
    // Not of a folder that is no more, nor of a file changed since: that one is asked for again.
    if (const auto file = m_files.find(job.name); file != m_files.end() && file->version == job.version && Storyboard::scenePath(m_folder, job.name) == job.path) {
        keep(job.name, *file, {drawn.model, drawn.problem});
        if (!drawn.image.isNull())
            m_pictures.insert(job.key, {drawn.image, drawn.missing, job.version, Storyboard::describe(job.scene), job.area, job.frame, m_clock});
        forget();
        emit changed();
    }
    next();
}

void SceneStore::look()
{
    if (!m_folder.isEmpty() && m_watcher.directories().isEmpty() && QFileInfo(m_folder).isDir())
        m_watcher.addPath(m_folder);
    for (auto it = m_files.begin(); it != m_files.end(); ++it) {
        const QString path = Storyboard::scenePath(m_folder, it.key()), stamp = stampOf(path);
        if (!stamp.isEmpty() && !m_watcher.files().contains(path))   // a file replaced by another is not watched any more
            m_watcher.addPath(path);
        if (stamp == it->stamp)
            continue;
        ++it->version;
        it->stamp = stamp;
        it->problem.clear();
        it->model.reset();
    }
    emit changed();   // the files there are may be others too
    emit filesChanged();
}

void SceneStore::forget()
{
    const auto oldest = [](auto& all, const auto& counts) {
        auto found = all.end();
        for (auto it = all.begin(); it != all.end(); ++it)
            if (counts(*it) && (found == all.end() || it->used < found->used))
                found = it;
        return found;
    };
    const auto  read      = [](const File& f) { return f.model != nullptr; };
    std::size_t triangles = 0;
    for (const File& f : std::as_const(m_files))
        triangles += f.model ? f.model->triangleCount() : 0;
    while (triangles > k_mostTriangles && std::ranges::count_if(m_files, read) > 1) {
        const auto it = oldest(m_files, read);
        triangles -= it->model->triangleCount();
        it->model.reset();
    }
    qint64 bytes = 0;
    for (const Picture& p : std::as_const(m_pictures))
        bytes += p.image.sizeInBytes();
    while (bytes > k_mostPictures && m_pictures.size() > 1) {
        const auto it = oldest(m_pictures, [](const Picture&) { return true; });
        bytes -= it->image.sizeInBytes();
        m_pictures.erase(it);
    }
}
