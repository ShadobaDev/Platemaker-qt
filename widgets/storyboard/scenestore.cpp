#include "scenestore.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <array>
#include <exception>
#include <span>

namespace {

//! The widths pictures are drawn at: the next one up is shown a little smaller, so that zooming does not draw them all anew.
constexpr std::array k_widths{320, 640, 1280, 2560};
constexpr int        k_wideEnough = 1280;   //!< One wider is drawn with a ray to a pixel: it takes long, and is mostly shown smaller.

constexpr int       k_settleMs     = 300;
constexpr qsizetype k_mostJobs     = 64;            //!< Asked for and not drawn: the oldest are out of sight by then.
constexpr qsizetype k_mostModels   = 4;
constexpr qint64    k_mostPictures = 256LL << 20;   //!< In bytes.

QString stampOf(const QString& path)
{
    const QFileInfo file(path);
    return file.exists() ? QStringLiteral("%1 %2").arg(file.lastModified().toMSecsSinceEpoch()).arg(file.size()) : QString();
}

//! All that decides what @p scene shows but its file's bytes.
QString describe(const Script::Scene& scene)
{
    QStringList parts;
    for (const Script::Entry& e : scene.meta)
        if (e.key != Script::k_area)
            parts << e.key + u'=' + e.value;
    for (const Script::Scene::Version& v : scene.versions)
        parts << v.of + u'@' + v.version;
    for (const QString& thing : scene.hidden)
        parts << u'-' + thing;
    return parts.join(u'\n');
}

//! And all that decides its picture, but its width.
QString describe(const Script::Scene& scene, const QRectF& area, QSizeF frame)
{
    QStringList parts{describe(scene)};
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

QStringList SceneStore::files() const
{
    return m_folder.isEmpty() ? QStringList()
                              : QDir(m_folder).entryList({QStringLiteral("*.glb")}, QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase);
}

QString SceneStore::pathOf(const QString& name) const
{
    // A script may come from anybody: it names a file of this folder, or none.
    const QString clean = QDir::cleanPath(name);
    if (m_folder.isEmpty() || QDir::isAbsolutePath(clean) || clean == QLatin1StringView("..") || clean.startsWith(QLatin1StringView("../")))
        return {};
    return QDir(m_folder).filePath(clean);
}

SceneStore::File* SceneStore::known(const QString& name, QString& problem)
{
    const QString path = pathOf(name), nowhere = tr("%1 is not in the workspace's scenes folder.").arg(name);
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
        ask({QStringLiteral("%1\n%2").arg(file->version).arg(name), name, pathOf(name), 0, file->version, {}, {}, {}, {}});
    return out;
}

SceneStore::Shown SceneStore::shown(const Script::Text& panel, int width)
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
    const QString what   = describe(panel.scene, area, size);
    const auto    enough = std::ranges::find_if(k_widths, [width](int w) { return w >= width; });
    const int     wanted = enough == k_widths.end() ? k_widths.back() : *enough;
    const QString key    = keyOf(what, wanted);
    if (const auto it = m_pictures.find(key); it != m_pictures.end() && it->version == file->version) {
        it->used = m_clock;
        return {it->image, whole, {}, it->missing};
    }
    if (width > 0)
        ask({key, name, pathOf(name), wanted, file->version, file->model, panel.scene, area, size});

    for (auto w = k_widths.rbegin(); w != k_widths.rend(); ++w)   // meanwhile the largest there is
        if (const auto it = m_pictures.find(keyOf(what, *w)); it != m_pictures.end()) {
            it->used = m_clock;
            return {it->image, whole, {}, it->missing};
        }
    // The frame is being resized: what it showed last, where that lies behind it now.
    const QString  shot = describe(panel.scene);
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
    m_pool.start([this, job, stop = m_stop.get_token()] {
        const Drawn drawn = draw(job, stop);
        QMetaObject::invokeMethod(this, [this, job, drawn] { take(job, drawn); }, Qt::QueuedConnection);
    });
}

SceneStore::Drawn SceneStore::draw(const Job& job, const std::stop_token& stop)
{
    Drawn out{job.model, {}, {}, {}};
    try {
        if (!out.model) {
            QFile file(job.path);
            if (!file.open(QIODevice::ReadOnly)) {
                out.problem = tr("%1 cannot be read: %2").arg(job.name, file.errorString());
                return out;
            }
            const QByteArray bytes = file.readAll();
            out.model = std::make_shared<const glbsketch::Scene>(glbsketch::Scene::read(std::as_bytes(std::span(bytes.constData(), std::size_t(bytes.size())))));
        }
        if (job.width == 0)
            return out;
        const glbsketch::Shot shot = Storyboard::shotOf(job.scene, *out.model, job.area.width() / job.area.height());
        out.image = Storyboard::pictureOf(shot, *out.model, job.area, job.frame, job.width, {.fineness = job.width > k_wideEnough ? 1 : 2, .grid = Storyboard::gridOf(job.scene)}, stop);
        for (const std::string& name : glbsketch::missingNames(*out.model, shot))
            out.missing << QString::fromStdString(name);
    } catch (const glbsketch::SceneError& e) {
        out.problem = tr("%1 cannot be shown. %2").arg(job.name, QString::fromUtf8(e.what()));
    } catch (const std::exception&) {   // no memory left for it
        out.problem = tr("%1 is too large for this computer.").arg(job.name);
    }
    return out;
}

void SceneStore::take(const Job& job, const Drawn& drawn)
{
    m_now.clear();
    // Not of a folder that is no more, nor of a file changed since: that one is asked for again.
    if (const auto file = m_files.find(job.name); file != m_files.end() && file->version == job.version && pathOf(job.name) == job.path) {
        file->model   = drawn.model;
        file->problem = drawn.problem;
        for (Job& waiting : m_jobs)
            if (waiting.name == job.name && waiting.version == job.version)
                waiting.model = drawn.model;
        if (!drawn.image.isNull())
            m_pictures.insert(job.key, {drawn.image, drawn.missing, job.version, describe(job.scene), job.area, job.frame, m_clock});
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
        const QString path = pathOf(it.key()), stamp = stampOf(path);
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
    const auto read = [](const File& f) { return f.model != nullptr; };
    while (std::ranges::count_if(m_files, read) > k_mostModels)
        oldest(m_files, read)->model.reset();
    qint64 bytes = 0;
    for (const Picture& p : std::as_const(m_pictures))
        bytes += p.image.sizeInBytes();
    while (bytes > k_mostPictures && m_pictures.size() > 1) {
        const auto it = oldest(m_pictures, [](const Picture&) { return true; });
        bytes -= it->image.sizeInBytes();
        m_pictures.erase(it);
    }
}
