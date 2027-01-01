// The PSD files a storyboarded chapter is drawn on: what the Storyboard page tells of them, making them, and the pages
// drawn compared with the storyboard (pagefiles.hpp has the rules).

#include "mainwindow.hpp"
#include "ui_mainwindow.h"

#include "advisories.hpp"
#include "behindprogress.hpp"
#include "history.hpp"
#include "pagefiles.hpp"
#include "profileimpact.hpp"
#include "project.hpp"
#include "scenestore.hpp"
#include "scriptstore.hpp"

#include <platemaker/core/processing_pipeline/processing_pipeline.hpp>
#include <platemaker/core/template_generator/template_generator.hpp>
#include <platemaker/infrastructure/file/file_meta_data.hpp>
#include <platemaker/infrastructure/workspace_editor/workspace_editor.hpp>

#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QStatusBar>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

using Platemaker::Core::TemplateGenerator;
using Platemaker::Infrastructure::FileMetaData;
using Platemaker::Models::CanvasProfile;
using Storyboard::PageFile;

namespace {

const QString k_storyboardKey = QStringLiteral("storyboard/");   //!< The advisories', with the project's uid.
const QString k_scenesKey     = QStringLiteral("scenes/");
//! The strip's pages are measured on one so wide, in pixels: nothing is drawn, and a height comes out to a hundred-thousandth of a width.
constexpr int k_measuredWidth = 100'000;

const QString k_guideLayer    = QStringLiteral("Guide");

//! The folder of the file @p path (under the templates folder), in the folder @p templates.
QString folderOf(const QString &templates, const QString &path)
{
    return QFileInfo(QDir(templates).filePath(path)).absolutePath();
}

//! The size of the picture @p path as it is shown; read again only when the file changes.
QSize pictureSize(const QString &path)
{
    static QHash<QString, std::pair<QDateTime, QSize>> known;
    const QDateTime changed = QFileInfo(path).lastModified();
    if (const auto it = known.constFind(path); it != known.cend() && it->first == changed)
        return it->second;
    QImageReader reader(path);
    QSize        size = reader.size();
    if (reader.transformation() & QImageIOHandler::TransformationRotate90)
        size.transpose();
    known.insert(path, {changed, size});
    return size;
}

//! The hash of the file @p path, empty for none; read again only when the file changes.
QString hashOf(const QString &path)
{
    struct Known { QDateTime changed; qint64 size; QString sha256; };
    static QHash<QString, Known> known;
    const QFileInfo              file(path);
    if (path.isEmpty() || !file.exists())
        return {};
    if (const auto it = known.constFind(path); it != known.cend() && it->changed == file.lastModified() && it->size == file.size())
        return it->sha256;
    QString sha256;
    try {
        sha256 = QString::fromStdString(FileMetaData::computeFileSha256(path.toStdString()));
    } catch (const std::exception &) {   // being written: asked again when it is
        return {};
    }
    known.insert(path, {file.lastModified(), file.size(), sha256});
    return sha256;
}

}  // namespace

Script::Strip MainWindow::storyboardStripOf(int projectIndex, QStringList *fileNames) const
{
    using Platemaker::Models::InputFile;
    struct Known { QDateTime changed; QString cropped; std::optional<double> height; };
    static QHash<QString, Known> known;   // by path

    Script::Strip strip = scriptStripOf(projectIndex, fileNames);
    if (strip.pages.isEmpty())
        return strip;
    const auto &project = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)];
    QStringList profiles;   // all that decides which margins come off
    for (const std::string &id : project.canvasProfileIds())
        profiles << QString::fromStdString(id);
    for (const CanvasProfile &p : m_workspace.canvasProfiles())
        profiles << QString::fromStdString(p.id + ':' + Platemaker::Models::canvasRenderFingerprint(p));
    const QString cropped = profiles.join(u'/');

    const std::vector<InputFile> inputs = project.inputsInOrder();
    std::vector<InputFile>       asked;
    for (const InputFile &input : inputs) {
        const QString path = QString::fromStdString(input.filePath);
        const auto    it   = known.constFind(path);
        if (it == known.cend() || it->changed != QFileInfo(path).lastModified() || it->cropped != cropped)
            asked.push_back(input);
    }
    if (!asked.empty()) {
        Platemaker::Models::OutputProfile wide;
        wide.targetWidth = k_measuredWidth;
        const auto measured = Platemaker::Core::ProcessingPipeline::layoutPagesFromHeaders(asked, wide, m_workspace.canvasProfiles(), project.canvasProfileIds());
        for (std::size_t i = 0; i < asked.size() && i < measured.size(); ++i) {
            const auto   &g    = measured[i];
            const QString path = QString::fromStdString(asked[i].filePath);
            // One thought to be missing was not looked at: asked again, as it may be back.
            const bool looked = asked[i].status != Platemaker::Models::FileStatus::Missing;
            known.insert(path, {looked ? QFileInfo(path).lastModified() : QDateTime(), cropped,
                                g.readable && g.width > 0 ? std::optional(double(g.height) / g.width) : std::nullopt});
        }
    }
    for (const InputFile &input : inputs)
        strip.heights.append(known.value(QString::fromStdString(input.filePath)).height);
    return strip;
}

QString MainWindow::templatesFolder() const
{
    return QDir(QFileInfo(m_workspacePath).absolutePath()).filePath(Storyboard::k_templatesFolder);
}

CanvasProfile MainWindow::canvasFor(int projectIndex, const Storyboard::Shape &page, int height) const
{
    const auto fits = [&](const CanvasProfile &p) {
        return p.canvasSize.width == page.width + page.across() && p.canvasSize.height == height + page.down()
               && p.margins.top == page.top && p.margins.right == page.right && p.margins.bottom == page.bottom && p.margins.left == page.left;
    };
    const auto &palette = m_workspace.canvasProfiles();
    const auto &own     = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)].canvasProfileIds();
    const CanvasProfile *found = nullptr, *like = palette.empty() ? nullptr : &palette.front();
    for (auto id = own.rbegin(); id != own.rend(); ++id)   // the project's first is left standing
        if (const auto at = std::ranges::find(palette, *id, &CanvasProfile::id); at != palette.end()) {
            like = &*at;
            if (fits(*at))
                found = like;
        }
    if (!found)
        if (const auto at = std::ranges::find_if(palette, fits); at != palette.end())
            found = &*at;
    if (found)
        return *found;

    // None: one like the project's own, of this size, named after it.
    CanvasProfile made = like ? *like : CanvasProfile{};
    made.id.clear();
    made.templates.clear();
    made.canvasSize     = {page.width + page.across(), height + page.down()};
    made.margins.top    = page.top;
    made.margins.right  = page.right;
    made.margins.bottom = page.bottom;
    made.margins.left   = page.left;
    static const QRegularExpression k_size(QStringLiteral("\\s*\\d+\\s*[x×]\\s*\\d+"), QRegularExpression::UseUnicodePropertiesOption);
    QString name = like ? QString::fromStdString(like->name).remove(k_size).trimmed() : tr("Page");
    made.name    = QStringLiteral("%1 %2x%3").arg(name).arg(page.width).arg(height).trimmed().toStdString();
    made.dpi     = page.dpi;
    return made;
}

//! What a page's file is made of: its canvas profile (as the file is written) and what it shows, its scenes from the folder @p scenes.
static QJsonObject contentsWith(CanvasProfile canvas, const Script::Document &script, const Storyboard::Page &page, const Storyboard::Shape &shape,
                                const QString &scenes)
{
    canvas.dpi = shape.dpi;
    return Storyboard::contentsOf(script, page, shape.width,
                                  QString::fromStdString(TemplateGenerator::templateSignature(canvas, Platemaker::Models::TemplateFormat::Psd)),
                                  [&](const QString &scene) { return hashOf(Storyboard::scenePath(scenes, scene)); });
}

QList<PageFile> MainWindow::pageFilesOf(int projectIndex, const Script::Document &script) const
{
    const Storyboard::Shape       shape     = Storyboard::shapeOf(script, canvasesOf(projectIndex).first);
    const QList<Storyboard::Page> pages     = Storyboard::pagesOf(script);
    const QString                 templates = templatesFolder(), uid = projectUidAt(projectIndex);
    QHash<QString, Storyboard::Records> records;   // by folder
    QHash<QString, QString>             pictures;  // by the page's uid
    for (const auto &input : m_workspace.projectItems[static_cast<std::size_t>(projectIndex)].getInputImages())
        pictures.insert(QString::fromStdString(input.uid), QFileInfo(QString::fromStdString(input.filePath)).fileName());
    QList<PageFile>                     files;
    for (const Storyboard::Page &page : pages) {
        PageFile          &file = files.emplace_back();
        const Script::Page &box = script.pages[page.box];
        file.path               = Storyboard::templateOf(box);
        const auto height       = page.height(shape.width);
        const CanvasProfile canvas = height ? canvasFor(projectIndex, shape, *height) : CanvasProfile{};
        if (!canvas.id.empty())
            file.profile = QString::fromStdString(canvas.name);
        if (const QString id = Script::valueOf(box.meta, Script::k_pageId); !id.isEmpty()) {
            file.state   = PageFile::State::Drawn;
            file.picture = pictures.value(id);
            continue;
        }
        if (file.path.isEmpty() || m_workspacePath.isEmpty())
            continue;   // not made
        const QString folder = folderOf(templates, file.path);
        if (!records.contains(folder))
            records.insert(folder, Storyboard::readRecords(folder));
        const auto record = records[folder].constFind(QFileInfo(file.path).fileName());
        const bool known  = record != records[folder].cend();
        if (known && record->project != uid) {   // another chapter's: the script came from there
            file.path.clear();
        } else if (!QFileInfo::exists(QDir(templates).filePath(file.path))) {
            file.state = PageFile::State::Missing;
        } else if (!known) {
            file.state = PageFile::State::Outdated;
            file.why   = tr("not known what it was made from");
        } else {
            const Storyboard::Changes changes = height ? Storyboard::changesOf(record->contents, contentsWith(canvas, script, page, shape, scenesFolder())) : Storyboard::Changes{true};
            file.state = changes.any() ? PageFile::State::Outdated : PageFile::State::UpToDate;
            file.reframed = changes.frames;
            QStringList why;
            if (changes.canvas)
                why << tr("canvas");
            if (changes.colours)
                why << tr("colours");
            if (changes.count)
                why << tr("panels added or removed");
            for (const int panel : changes.panels)
                why << tr("panel %1").arg(page.first + panel + 1);
            for (const int panel : changes.views)
                why << tr("panel %1's view").arg(page.first + panel + 1);
            why += changes.scenes;
            file.why = why.join(QStringLiteral(", "));
        }
    }
    return files;
}

void MainWindow::makePageFiles(const QString &projectUid, const QList<int> &wanted, bool apart)
{
    const int idx = projectIndexForUid(projectUid);
    if (idx < 0)
        return;
    if (m_workspacePath.isEmpty()) {
        QMessageBox::information(this, tr("PSD files"), tr("Save the workspace first: the files are kept in a folder beside it."));
        return;
    }
    if (!canWriteWorkspace())
        return;

    // --- What is to be made --------------------------------------------------------------------------
    struct Job
    {
        int           page;
        CanvasProfile canvas;   // with no id: made with the file
        QString       path;     // under the templates folder
        QJsonObject   contents;
        QString       sha256;   // once made
    };
    const Script::Document  before    = m_scripts.document(projectUid);
    Script::Document        script    = before;
    Script::follow(script, storyboardStripOf(idx));   // as the Storyboard page shows it
    const Storyboard::Shape shape     = Storyboard::shapeOf(script, canvasesOf(idx).first);
    const auto              pages     = Storyboard::pagesOf(script);
    const QString           templates = templatesFolder(), scenes = scenesFolder();
    Script::Document        named     = script;   // a file that is another chapter's is not this one's to name after
    const QList<PageFile>   files     = pageFilesOf(idx, script);
    for (int p = 0; p < pages.size(); ++p)
        if (files[p].path.isEmpty())
            Storyboard::setTemplate(named.pages[pages[p].box], {});
    QString stem = Script::fileSafe(QString::fromStdString(m_workspace.projectItems[static_cast<std::size_t>(idx)].name));
    while (stem.endsWith(u'.') || stem.endsWith(u' '))   // Windows drops them from a folder's name
        stem.chop(1);
    const QStringList paths = Storyboard::templatesFor(named, stem);

    std::vector<Job>                    jobs;
    QHash<QString, Storyboard::Records> records;   // by folder
    for (const int p : wanted) {
        const auto height = p >= 0 && p < pages.size() ? pages[p].height(shape.width) : std::nullopt;
        if (!height)
            continue;
        const CanvasProfile canvas = canvasFor(idx, shape, *height);
        jobs.push_back({p, canvas, paths[p], contentsWith(canvas, script, pages[p], shape, scenes), {}});
        const QString folder = folderOf(templates, paths[p]);
        if (!QDir().mkpath(folder)) {
            QMessageBox::critical(this, tr("PSD files"), tr("Cannot create the folder:\n%1").arg(QDir::toNativeSeparators(folder)));
            return;
        }
        if (!records.contains(folder))
            records.insert(folder, Storyboard::readRecords(folder));
    }
    if (jobs.empty())
        return;

    // --- Made on a worker; the window waits, and can cancel -----------------------------------------
    const Platemaker::Models::OutputProfile unused;   // the generator asks for one and reads nothing of it
    const QFont                             letters = font();
    const auto                              placed  = Storyboard::layOut(script);
    QStringList                             unlike;   // panels without their scene, or not all of it
    const Outcome out = behindProgress(this, tr("Making %n PSD file(s)…", nullptr, int(jobs.size())),
        [&](const Progress &progress, const Platemaker::Infrastructure::CancellationToken *cancel) {
            QHash<QString, SceneStore::Read> models;   // by the scene's name
            for (std::size_t j = 0; j < jobs.size(); ++j) {
                if (cancel->isCancelled())
                    return false;
                Job          &job  = jobs[j];
                const QString file = QDir(templates).filePath(job.path);
                if (QFileInfo::exists(file)) {   // only one that is as it was made is written over
                    const auto &had    = std::as_const(records)[folderOf(templates, job.path)];
                    const auto  record = had.constFind(QFileInfo(job.path).fileName());
                    if (record == had.cend() || record->project != projectUid
                        || record->sha256.toStdString() != FileMetaData::computeFileSha256(file.toStdString()))
                        job.path = Storyboard::freeBeside(templates, job.path);
                }
                // Each panel's scene on a layer of its own, under the guide.
                std::vector<Storyboard::SceneLayer>            pictures;
                std::vector<Platemaker::Core::TemplateLayer>   layers;
                QStringList                                    unread;
                for (int p = pages[job.page].first; p <= pages[job.page].last; ++p) {
                    if (cancel->isCancelled())
                        return false;
                    const Script::Text  &panel = script.pages[placed[p].page].texts[placed[p].text];
                    const Script::Scene &scene = panel.scene;
                    const QString        name  = scene.file();
                    const auto           lay   = [&](const glbsketch::Scene *model) {
                        const Storyboard::SceneLayer &made = pictures.emplace_back(Storyboard::sceneLayerOf(script, placed[p], pages[job.page], shape, model, apart));
                        const auto on = [&](const QString &layer, const QImage &image) {
                            layers.push_back({layer.toStdString(), made.place.left(), made.place.top(), made.place.width(), made.place.height(), image.constBits(), 1.0, made.mask.data()});
                        };
                        on(tr("Scene %1").arg(p + 1), made.image);
                        if (!made.characters.isNull())
                            on(tr("Characters %1").arg(p + 1), made.characters);
                    };
                    const bool behind = Storyboard::coloursOf(script, &panel).background.isValid();
                    if (name.isEmpty()) {
                        if (behind)
                            lay(nullptr);
                        continue;
                    }
                    if (!models.contains(name))
                        models.insert(name, SceneStore::readFile(Storyboard::scenePath(scenes, name), name));
                    const SceneStore::Read &read = models[name];
                    if (!read.model) {
                        unread << name;
                        unlike << tr("Panel %1: %2").arg(p + 1).arg(read.problem);
                        if (behind)
                            lay(nullptr);
                        continue;
                    }
                    lay(read.model.get());
                    if (const QStringList missing = Storyboard::missingFrom(scene, *read.model); !missing.isEmpty())
                        unlike << tr("Panel %1: not in %2: %3.").arg(QString::number(p + 1), name, missing.join(QStringLiteral(", ")));
                }
                const QImage guide = Storyboard::guideOf(script, pages[job.page], shape, letters, unread);
                layers.push_back({k_guideLayer.toStdString(), 0, 0, guide.width(), guide.height(), guide.constBits()});
                CanvasProfile canvas = job.canvas;
                canvas.dpi           = shape.dpi;
                auto options         = TemplateGenerator::optionsFor(canvas);
                options.format       = Platemaker::Models::TemplateFormat::Psd;   // a PNG has no layers
                options.layers       = std::move(layers);
                job.sha256 = QString::fromStdString(
                    TemplateGenerator{}.generate(canvas, unused, QDir(templates).filePath(job.path).toStdString(), options));
                progress(j + 1, jobs.size());
            }
            return true;
        });

    // --- What was made is kept, all of it or not ------------------------------------------------------
    QStringList problems, beside;
    if (!out.error.isEmpty())
        problems << out.error;
    std::erase_if(jobs, [](const Job &job) { return job.sha256.isEmpty(); });
    for (const Job &job : jobs) {
        records[folderOf(templates, job.path)].insert(QFileInfo(job.path).fileName(), {projectUid, job.sha256, job.contents});
        if (job.path != paths[job.page])
            beside << QFileInfo(job.path).fileName();
    }
    for (auto it = records.cbegin(); it != records.cend(); ++it)
        if (!Storyboard::writeRecords(it.key(), *it))
            problems << tr("Cannot write %1: what the files were made from will not be known.").arg(QDir::toNativeSeparators(QDir(it.key()).filePath(Storyboard::k_records)));

    // The profiles, each once, on the workspace's timeline; then the project's part, one step of its own.
    std::vector<std::string> ids;
    const auto               idOf = [&](const Job &job) {
        const auto &palette = m_workspace.canvasProfiles();
        const auto  at      = std::ranges::find_if(palette, [&](const CanvasProfile &p) {
            return job.canvas.id.empty() ? p.name == job.canvas.name && Platemaker::Models::sameProfileContent(p, job.canvas) : p.id == job.canvas.id;
        });
        return at == palette.end() ? std::string() : at->id;
    };
    commitWorkspaceEdit(tr("Add canvas profiles"), [&] {
        for (const Job &job : jobs) {
            std::string id = idOf(job);
            if (id.empty()) {
                id = Platemaker::Infrastructure::WorkspaceEditor(m_workspace).addCanvasProfile(job.canvas);
                logAction(LogLevel::Info, tr("Added the canvas profile %1").arg(QString::fromStdString(job.canvas.name)));
            }
            if (std::ranges::find(ids, id) == ids.end())
                ids.push_back(id);
        }
    });
    const bool same = m_scripts.document(projectUid) == before;
    if (!same)
        problems << tr("The script was changed meanwhile, so it does not say which file is whose. Make the files again.");
    historyFor(idx)->edit(tr("Make PSD files"), {{History::k_script}}, [&] {
        if (same) {
            Script::Document now = script;
            for (const Job &job : jobs)
                Storyboard::setTemplate(now.pages[pages[job.page].box], job.path);
            m_scripts.setDocument(projectUid, now);
        }
        // A project that names its profiles names these too; one that names none takes any.
        std::vector<std::string> own = m_workspace.projectItems[static_cast<std::size_t>(idx)].canvasProfileIds();
        const std::size_t        had = own.size();
        for (const std::string &id : ids)
            if (std::ranges::find(own, id) == own.end())
                own.push_back(id);
        if (Project *project = projectWidget(idx); project && had > 0 && own.size() > had)
            problems += project->assignProfiles(own, std::nullopt);
    });
    setDirty(isWorkspaceModified());
    refreshScriptEditor(dockForScriptEditor(idx));
    refreshStoryboard(idx);

    if (!jobs.empty()) {
        const QString told = tr("Made %n PSD file(s) in %1", nullptr, int(jobs.size()))
                                 .arg(QDir::toNativeSeparators(QFileInfo(Storyboard::k_templatesFolder + u'/' + jobs.front().path).path()));
        logAction(LogLevel::Info, told);
        statusBar()->showMessage(told, k_noticeMs);
    }
    if (!unlike.isEmpty())
        problems << tr("Some scenes are not on the pages as the storyboard has them:") + u'\n' + unlike.join(u'\n');
    if (!beside.isEmpty())
        problems << tr("Changed outside Platemaker, or not made by it, so the new files are beside the old ones: %1").arg(beside.join(QStringLiteral(", ")));
    if (!problems.isEmpty())
        QMessageBox::warning(this, tr("PSD files"), problems.join(QStringLiteral("\n\n")));
}

QStringList MainWindow::unusedCanvasProfiles() const
{
    const auto                &palette = m_workspace.canvasProfiles();
    QList<Storyboard::Chapter> chapters;
    QList<QSize>               strip;
    QStringList                first;   // each project's: a new page is made like it
    for (int i = 0; i < static_cast<int>(m_workspace.projectItems.size()); ++i) {
        const auto   &project = m_workspace.projectItems[static_cast<std::size_t>(i)];
        const QString uid     = projectUidAt(i);
        if (!m_scripts.error(uid).first.isEmpty())
            return {};
        const Script::Document        script = m_scripts.document(uid);
        const QList<Storyboard::Page> pages  = Storyboard::pagesOf(script);
        if (!pages.isEmpty()) {
            Storyboard::Chapter &chapter = chapters.emplace_back(Storyboard::shapeOf(script, canvasesOf(i).first));
            for (const Storyboard::Page &page : pages)
                if (const auto height = page.height(chapter.page.width))
                    chapter.heights.append(*height);
        }
        for (const auto &input : project.getInputImages())   // as it is now, and as it was rendered
            strip << pictureSize(QString::fromStdString(input.filePath)) << QSize(input.width, input.height);
        const auto &own = project.canvasProfileIds();
        const auto  at  = std::ranges::find_if(own, [&](const std::string &id) { return std::ranges::find(palette, id, &CanvasProfile::id) != palette.end(); });
        if (at != own.end())
            first << QString::fromStdString(*at);
        else if (!palette.empty())
            first << QString::fromStdString(palette.front().id);
    }
    QStringList out;
    for (const CanvasProfile &p : palette)
        if (const QString id = QString::fromStdString(p.id); !first.contains(id) && Storyboard::isLeftOver(shapeOfCanvas(p), chapters, strip))
            out << id;
    return out;
}

QStringList MainWindow::orphanedPageFiles() const
{
    QSet<QString> used;
    for (int i = 0; i < static_cast<int>(m_workspace.projectItems.size()); ++i) {
        const QString uid = projectUidAt(i);
        if (!m_scripts.error(uid).first.isEmpty())
            return {};
        for (const Script::Page &box : m_scripts.document(uid).pages)
            used.insert(Storyboard::templateOf(box).toLower());
    }
    const QDir  templates(templatesFolder());
    QStringList out;
    for (const QString &folder : templates.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const Storyboard::Records records = Storyboard::readRecords(templates.filePath(folder));
        for (auto it = records.cbegin(); it != records.cend(); ++it)
            if (const QString path = folder + u'/' + it.key();
                !used.contains(path.toLower()) && !it->sha256.isEmpty() && hashOf(templates.filePath(path)) == it->sha256)
                out << path;
    }
    out.sort();
    return out;
}

void MainWindow::removeUnused(QWidget *parent)
{
    if (!canWriteWorkspace())
        return;
    const QStringList unused = unusedCanvasProfiles(), orphaned = orphanedPageFiles();
    if (unused.isEmpty() && orphaned.isEmpty()) {
        QMessageBox::information(parent, tr("Remove unused"), tr("No canvas profile and no PSD file is left from a storyboard cut otherwise."));
        return;
    }

    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("RemoveUnused"));
    dlg.setWindowTitle(tr("Remove unused"));
    auto *intro = new QLabel(tr("Left behind by storyboards that were cut otherwise since. Untick what you still draw on: a page drawn on a canvas "
                                "with no profile is added without its margins cropped."));
    intro->setWordWrap(true);
    auto *tree = new QTreeWidget;
    tree->setObjectName(QStringLiteral("unused"));
    tree->setHeaderHidden(true);
    tree->setColumnCount(2);
    const auto group = [tree](const QString &title) {
        auto *row = new QTreeWidgetItem(tree, {title});
        row->setFlags(row->flags() | Qt::ItemIsAutoTristate | Qt::ItemIsUserCheckable);
        return row;
    };
    const auto entry = [](QTreeWidgetItem *in, const QString &text, const QString &more, const QString &key) {
        auto *row = new QTreeWidgetItem(in, {text, more});
        row->setCheckState(0, Qt::Checked);
        row->setData(0, Qt::UserRole, key);
    };
    QTreeWidgetItem *profiles = unused.isEmpty() ? nullptr : group(tr("Canvas profiles"));
    QTreeWidgetItem *files    = orphaned.isEmpty() ? nullptr : group(tr("PSD files with no page, to the Recycle Bin"));
    for (const CanvasProfile &p : m_workspace.canvasProfiles())
        if (const QString id = QString::fromStdString(p.id); unused.contains(id))
            entry(profiles, QString::fromStdString(p.name), tr("%1 × %2 px").arg(p.canvasSize.width).arg(p.canvasSize.height), id);
    for (const QString &path : orphaned)
        entry(files, path, locale().formattedDataSize(QFileInfo(QDir(templatesFolder()).filePath(path)).size()), path);
    tree->expandAll();
    tree->resizeColumnToContents(0);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto *remove  = buttons->addButton(tr("Remove"), QDialogButtonBox::AcceptRole);
    remove->setObjectName(QStringLiteral("remove"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    const auto ticked = [](const QTreeWidgetItem *in) {
        QStringList out;
        for (int i = 0; in && i < in->childCount(); ++i)
            if (in->child(i)->checkState(0) == Qt::Checked)
                out << in->child(i)->data(0, Qt::UserRole).toString();
        return out;
    };
    connect(tree, &QTreeWidget::itemChanged, &dlg, [=] { remove->setEnabled(!ticked(profiles).isEmpty() || !ticked(files).isEmpty()); });
    auto *layout = new QVBoxLayout(&dlg);
    layout->addWidget(intro);
    layout->addWidget(tree);
    layout->addWidget(buttons);
    constexpr QSize k_roomy(560, 420);
    dlg.resize(k_roomy);
    if (dlg.exec() != QDialog::Accepted)
        return;

    if (const QStringList ids = ticked(profiles); !ids.isEmpty()) {
        std::vector<CanvasProfile> palette = m_workspace.canvasProfiles();
        std::erase_if(palette, [&](const CanvasProfile &p) { return ids.contains(QString::fromStdString(p.id)); });
        if (!confirmCanvasPalette(parent, m_workspace, palette, PaletteChange::Delete))
            return;
        commitWorkspaceEdit(tr("Remove unused canvas profiles"), [&] {
            Platemaker::Infrastructure::WorkspaceEditor(m_workspace).replaceCanvasProfiles(std::move(palette));
            setDirty(true);
        });
        logAction(LogLevel::Info, tr("Removed %n unused canvas profile(s)", nullptr, int(ids.size())));
    }

    const QDir        templates(templatesFolder());
    const QStringList still = orphanedPageFiles();   // one saved in a drawing program while the list was open is not
    QStringList       left;
    for (const QString &path : ticked(files)) {
        if (!still.contains(path) || !QFile::moveToTrash(templates.filePath(path))) {
            left << path;
            continue;
        }
        const QString       folder  = folderOf(templates.path(), path);
        Storyboard::Records records = Storyboard::readRecords(folder);
        records.remove(QFileInfo(path).fileName());
        (void)Storyboard::writeRecords(folder, records);   // one kept of a file that is gone costs nothing
        logAction(LogLevel::Info, tr("Moved unused file to the Recycle Bin: %1").arg(path));
    }
    if (!left.isEmpty())
        QMessageBox::warning(parent, tr("Remove unused"),
                             tr("Not moved to the Recycle Bin, so left where they are: %1").arg(left.join(QStringLiteral(", "))));
}

void MainWindow::openPageFiles(const QString &projectUid)
{
    const int idx = projectIndexForUid(projectUid);
    if (idx < 0)
        return;
    for (const PageFile &file : pageFilesOf(idx, m_scripts.document(projectUid)))
        if (const QString folder = folderOf(templatesFolder(), file.path); !file.path.isEmpty() && QFileInfo::exists(folder)) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
            return;
        }
}

void MainWindow::refreshStoryboardAdvisory(int projectIndex)
{
    if (!m_advisories || projectIndex < 0 || projectIndex >= static_cast<int>(m_workspace.projectItems.size()))
        return;
    const auto   &project = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)];
    const QString uid     = QString::fromStdString(project.uid);
    const Script::Document script = m_scripts.document(uid);
    const auto openStoryboard = [this, uid] {
        const int at = projectIndexForUid(uid);
        openProjectDock(at);
        if (Project *widget = projectWidget(at))
            widget->showOwnPage(QLatin1StringView(Project::k_storyboardPage));
    };

    QStringList gone;
    for (const QString &scene : Storyboard::scenesOf(script))
        if (const QString file = Storyboard::scenePath(scenesFolder(), scene); file.isEmpty() || !QFileInfo::exists(file))
            gone << scene;
    if (gone.isEmpty()) {
        m_advisories->clear(k_scenesKey + uid);
    } else {
        Advisory a;
        a.level      = Advisory::Level::Warning;
        a.text       = tr("Scenes missing");
        a.detail     = tr("%1: panels of the storyboard show scenes that are not in the workspace's scenes folder. Rendering is unaffected.\n\n%2")
                           .arg(QString::fromStdString(project.name), gone.join(QStringLiteral("\n")));
        a.actionText = tr("Open the storyboard");
        a.projectUid = uid;
        a.action     = openStoryboard;
        m_advisories->raise(k_scenesKey + uid, a);
    }

    QList<std::pair<QString, std::optional<double>>> strip;
    QStringList                                      names;
    if (!Storyboard::pagesOf(script).isEmpty()) {   // else no picture is asked for
        const Script::Strip pages = storyboardStripOf(projectIndex, &names);
        for (int p = 0; p < pages.pages.size(); ++p)
            strip.append({pages.pages[p], pages.heights.value(p)});
    }
    Script::Document followed = script;   // each page drawn in its place among those of the storyboard
    Script::follow(followed, scriptStripOf(projectIndex));
    const Storyboard::Shape   shape   = Storyboard::shapeOf(script, canvasesOf(projectIndex).first);
    const Storyboard::Misfits misfits = Storyboard::misfitsOf(followed, shape, strip);
    if (!misfits.any()) {
        m_advisories->clear(k_storyboardKey + uid);
        return;
    }
    QStringList lines;
    if (misfits.tooMany > 0)
        lines << tr("There are %n page(s) more than the storyboard has.", nullptr, misfits.tooMany);
    for (const int page : misfits.heights)
        lines << tr("%1 is %2 px tall without its margins, on a strip %3 px wide: no page of the storyboard is.")
                     .arg(names[page]).arg(std::lround(*strip[page].second * shape.width)).arg(shape.width);
    Advisory a;
    a.level      = Advisory::Level::Warning;
    a.text       = tr("Pages unlike the storyboard");
    a.detail     = tr("%1: the pages drawn do not match the storyboard. Rendering is unaffected.\n\n%2")
                       .arg(QString::fromStdString(project.name), lines.join(QStringLiteral("\n")));
    a.actionText = tr("Open the storyboard");
    a.projectUid = uid;
    a.action     = openStoryboard;
    m_advisories->raise(k_storyboardKey + uid, a);
}
