#include "mainwindow.hpp"
#include "placename.hpp"
#include "advisories.hpp"
#include <QAbstractButton>
#include <QPushButton>
#include <functional>
#include "ui_mainwindow.h"
#include "project.hpp"
#include "canvasprofiledialog.hpp"
#include "managecanvasprofilesdialog.hpp"
#include "manageoutputprofilesdialog.hpp"
#include "outputprofiledialog.hpp"
#include "templatesdialog.hpp"
#include "renderworker.hpp"
#include "verticallabel.hpp"

#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QCollator>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFont>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QInputDialog>
#include <QKeySequence>
#include <QLineEdit>
#include <QListWidgetItem>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QProgressBar>
#include <QSet>
#include <QSettings>
#include <QTabBar>
#include <QTreeWidget>
#include <QScrollBar>
#include <QThread>
#include <QtConcurrent/QtConcurrentMap>
#include <QToolButton>
#include <QUrl>

#include <algorithm>
#include <unordered_set>
#include <utility>
#include <vector>
#include <platemaker/infrastructure/project_editor/project_editor.hpp>

// ---------------------------------------------------------------------------
// Render / processing
// ---------------------------------------------------------------------------

Project *MainWindow::projectWidget(int projectIndex) const
{
    // Return the Project widget for the project at the given model index, or nullptr if not found.
    if (QDockWidget *dock = dockForProject(projectIndex))
        return qobject_cast<Project *>(dock->widget());
    return nullptr;
}

Platemaker::Models::OutputProfile MainWindow::resolveOutputProfileFor(
    const Platemaker::Models::ProjectItem &project) const
{
    // Resolve the output profile for the given project. resolveOutputProfile() unions the
    // workspace's own profiles with the code-defined presets (a preset id resolves against the
    // catalogue), so a project may reference either. If the id resolves to nothing (unset, or a
    // stale id), fall back to the first user profile, else the Webtoon Standard preset — a valid
    // profile is always available because presets live in code.
    if (auto op = Platemaker::Models::resolveOutputProfile(m_workspace, project.outputProfileId()))
        return *op;
    return m_workspace.outputProfiles().empty()
        ? Platemaker::Models::webtoonStandardPreset()
        : m_workspace.outputProfiles().front();
}

void MainWindow::setActionStatus(const QString &projectName, const QString &action)
{
    // Set the action status message in the UI for the specified project.
    // This is displayed in the Action Status text browser.
    ui->textBrowserActionStatus->setPlainText(projectName + ": " + action);
    m_compactActionStatus->setText(ui->textBrowserActionStatus->toPlainText());
}

void MainWindow::setProjectStatus(const QString &message)
{
    // Set the project status message in the UI (e.g., "Rendering...", "Finished", etc.).
    // This is displayed in the Project Status text browser.
    ui->textBrowserProjectStatus->setPlainText(message);
    m_compactProjectStatus->setText(message);
}

void MainWindow::setProgressValue(int percent, bool error)
{
    // A slim (15px) bordered bar: dark trough for the empty part, grey fill, red on error/halt.
    // The whole sheet is (re)written each call — the only thing that varies is the chunk colour, and
    // this is called at most once per slice, so re-parsing the QSS is negligible.
    // The collapsed panel's vertical bar takes the same sheet, slim across its width instead.
    const auto sheet = [error](QLatin1String across) {
        return QStringLiteral(
            "QProgressBar {"
            "  border: 1px solid #555555;"
            "  border-radius: 2px;"
            "  background-color: #2b2b2b;"
            "  min-%1: 15px; max-%1: 15px;"
            "  text-align: center; color: #dddddd;"
            "}"
            "QProgressBar::chunk { background-color: %2; }")
            .arg(across, error ? QStringLiteral("#b41414") : QStringLiteral("#888888"));
    };
    ui->progressBar->setValue(percent);
    ui->progressBar->setStyleSheet(sheet(QLatin1String("height")));
    m_compactProgress->setValue(percent);
    m_compactProgress->setStyleSheet(sheet(QLatin1String("width")));
}

void MainWindow::setStopEnabled(bool enabled)
{
    ui->pushButtonStop->setEnabled(enabled);
    m_compactStop->setEnabled(enabled);
    ui->actionStop_Esc->setEnabled(enabled);
}

void MainWindow::onRenderToggle(int projectIndex)
{
    // Skip if no workspace is loaded.
    if (m_workspacePath.isEmpty()) {
        QMessageBox::information(this, tr("No Workspace"), tr("Open a workspace first."));
        return;
    }

    // Handle the Render/Stop button click from a Project widget. If a render is already
    // in progress, cancel it. Otherwise, start a new render for the specified project index.
    if (m_rendering) {
        if (projectIndex == m_renderProjectIndex)
            cancelRender();
        return;
    }
    // Single-project path: the "did it start?" result only matters to the batch queue.
    (void)startRender(projectIndex);
}

MainWindow::RenderGate MainWindow::askRenderGate(int projectIndex)
{
    if (!m_advisories)
        return RenderGate::Pass;

    const auto&   project = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)];
    const QString uid     = QString::fromStdString(project.uid);
    const QString name    = QString::fromStdString(project.name);

    // Derived now rather than trusted from the last edit: this is the one reader whose answer decides
    // what gets written to disk.
    refreshAdvisoriesFor(projectIndex);

    QList<Advisory> errors;
    for (const Advisory& a : m_advisories->forProject(uid))
        if (a.level == Advisory::Level::Error)
            errors << a;
    if (errors.isEmpty())
        return RenderGate::Pass;

    // A sweep does not stop to ask about one chapter — every chapter after it would wait on a dialog
    // nobody may be watching. It is skipped, and the batch summary says why.
    if (m_batchTotal > 0) {
        QStringList texts;
        for (const Advisory& e : errors)
            texts << e.text;
        m_batchSkipReason = texts.join(QStringLiteral(", "));
        return RenderGate::Stop;
    }

    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(tr("Render \"%1\"").arg(name));
    box.setText(tr("\"%1\" will not render the way it looks in the strip editor.").arg(name));
    QStringList details;
    for (const Advisory& e : errors)
        details << e.detail;
    box.setInformativeText(details.join(QStringLiteral("\n\n")));

    // A way to *look* ends the render — the artist went to look. A way to *resolve* renders afterwards,
    // provided nothing else still stands in the way; the re-run of the gate is what checks that.
    struct Offer {
        const QAbstractButton* button;
        std::function<void()>  run;
        bool                   resolves;
    };
    std::vector<Offer> offers;
    for (const Advisory& e : errors) {
        if (e.action && !e.actionText.isEmpty())
            offers.push_back({box.addButton(e.actionText, QMessageBox::ActionRole), e.action, false});
        if (e.resolve && !e.resolveText.isEmpty())
            offers.push_back({box.addButton(e.resolveText, QMessageBox::DestructiveRole), e.resolve, true});
    }
    const QAbstractButton* anyway = box.addButton(tr("Render anyway"), QMessageBox::AcceptRole);
    // Cancel is the default: a dialog that stands between the artist and a wrong deliverable must not
    // be dismissed into rendering by a reflexive Enter.
    box.setDefaultButton(box.addButton(QMessageBox::Cancel));
    box.exec();

    const QAbstractButton* clicked = box.clickedButton();
    if (clicked == anyway)
        return RenderGate::Pass;
    for (const Offer& o : offers) {
        if (clicked != o.button)
            continue;
        o.run();
        if (o.resolves)
            return RenderGate::Again;
        break;
    }
    setProjectStatus(tr("Render cancelled."));
    return RenderGate::Stop;
}

bool MainWindow::startRender(int projectIndex)
{
    // Every early return here means "not in flight" — the batch queue depends on that distinction
    // to move on to the next project instead of waiting for an end that will never come.

    // A render records hashes and writes outputs and logs; none of it over a folder taken over elsewhere.
    if (!canWriteWorkspace()) {
        m_batchSkipReason = tr("the workspace was taken over on another computer");
        return false;
    }

    // Skip if no workspace is loaded.
    if (m_workspacePath.isEmpty()) {
        QMessageBox::information(this, tr("No Workspace"), tr("Open a workspace first."));
        return false;
    }

    // Skip if a render is already running.
    if (m_rendering) {
        setProjectStatus(tr("A render is already running."));
        return false;
    }

    // Skip if the project index is out of bounds.
    if (projectIndex < 0 || projectIndex >= static_cast<int>(m_workspace.projectItems.size()))
        return false;

    auto &project = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)];
    const QString name = QString::fromStdString(project.name);

    // --- guards ---
    // A render asked for one project goes to the box to fill in and outlines it; a batch only skips.
    const auto showWhere = [this, projectIndex](EditScope part) {
        if (m_batchTotal != 0)
            return;
        openProjectDock(projectIndex);
        if (Project *pw = projectWidget(projectIndex))
            pw->showStep(part);
    };
    if (project.outputProfileId().empty()) {
        m_batchSkipReason = tr("output profile is not selected");
        setProjectStatus(tr("Choose an output profile in the project's Pages tab."));
        showWhere(EditScope::OutputProfile);
        return false;
    }
    if (project.getOutputDirectory().empty()) {
        m_batchSkipReason = tr("output directory is not selected");
        setProjectStatus(tr("Choose an output directory in the project's Pages tab."));
        showWhere(EditScope::OutputDirectory);
        return false;
    }
    if (project.getInputImages().empty()) {
        m_batchSkipReason = tr("project has no input files");
        setProjectStatus(tr("Project has no input files."));
        return false;
    }

    // Refresh file statuses against disk on the thread pool: hashing a chapter must not hold the window.
    // The token is reset here, not at the launch, so a Stop pressed while the files are looked at stands.
    m_cancelToken.reset();
    m_renderProjectIndex = projectIndex;
    m_rendering = true;
    m_renderDone = m_renderTotal = 0;
    setProjectStatus(tr("Checking files…"));
    setStopEnabled(true);
    if (auto *pw = projectWidget(projectIndex)) pw->setRendering(true);
    m_preflightCheck.setFuture(QtConcurrent::mapped(
        Platemaker::Infrastructure::ProjectEditor{project}.diskCheckRequests(),
        &Platemaker::Infrastructure::ProjectEditor::checkOnDisk));
    return true;
}

void MainWindow::onPreflightChecked()
{
    const int projectIndex = m_renderProjectIndex;
    if (m_preflightCheck.isCanceled() || m_cancelToken.isCancelled()) {
        m_batchSkipReason = tr("cancelled");
        setProjectStatus(tr("Render cancelled."));
        renderNotStarted(projectIndex, true);
        return;
    }
    // What the configuration changed comes from detectStaleness() in continueRender().
    const QList<Platemaker::Infrastructure::DiskCheck> results = m_preflightCheck.future().results();
    Platemaker::Infrastructure::ProjectEditor{m_workspace.projectItems[static_cast<std::size_t>(projectIndex)]}
        .applyDiskChecks({results.begin(), results.end()});
    if (auto *pw = projectWidget(projectIndex)) pw->populate();
    continueRender(projectIndex);
}

void MainWindow::renderNotStarted(int projectIndex, bool cancelled)
{
    if (auto *pw = projectWidget(projectIndex)) pw->setRendering(false);
    setStopEnabled(false);
    m_rendering          = false;
    m_renderProjectIndex = -1;

    if (m_batchTotal == 0)
        return;
    recordBatchSkip(projectIndex);   // a cancelled one too: the summary, and whoever asks after it, say so
    if (cancelled) {
        cancelBatch();
        return;
    }
    advanceBatch();
}

void MainWindow::continueRender(int projectIndex)
{
    auto &project = m_workspace.projectItems[static_cast<std::size_t>(projectIndex)];
    const QString name = QString::fromStdString(project.name);

    // Before the staleness: a file made again may not be byte for byte the one that is gone.
    restoreMissingOverlays(projectIndex);

    // Every reason the outputs could be stale, in one answer from the library. This and the CLI each
    // used to assemble the same five terms by hand — one rule kept in two repositories, which is one
    // place for a sixth axis to be added on one side only and silently forgotten on the other.
    const auto resolvedProfile = resolveOutputProfileFor(project);
    const auto staleness =
        project.detectStaleness(m_workspace.canvasProfiles(), resolvedProfile);
    const bool configChanged = staleness.configurationChanged();

    if (!staleness.needsRender()) {
        m_batchSkipReason = tr("up to date");
        setActionStatus(name, tr("Require action"));
        setProjectStatus(tr("Project is up to date — nothing to render."));
        renderNotStarted(projectIndex);
        return;
    }

    // The render gate. Here, after "nothing to render": a chapter that is already up to date loses
    // nothing by standing still, so it is not worth stopping to ask about. And before the settings
    // question, so nobody answers that one only to cancel at this one.
    switch (askRenderGate(projectIndex)) {
    case RenderGate::Stop:
        renderNotStarted(projectIndex);
        return;
    case RenderGate::Again:
        // A resolution changed the project under this call — objects deleted — so everything derived
        // above, the staleness first, describes the chapter as it was. Decide again; the files on disk
        // are what was just checked, untouched by the resolution.
        continueRender(projectIndex);
        return;
    case RenderGate::Pass:
        break;
    }

    // Config change: existing outputs (possibly in another format) will be
    // replaced and any that the new configuration no longer produces will be
    // deleted. Warn before doing destructive work.
    m_renderOrphanCandidates.clear();
    m_renderOrphanDir.clear();
    if (configChanged) {
        // No breakdown of which setting moved — it does not change the decision, which is
        // only ever "regenerate or not". What *does* matter is the consequence below.
        //
        // One wording for every branch, because the code takes the same action in every branch:
        // regenerate the slices, then delete whatever the new settings no longer produce. The text
        // used to promise "in place, nothing deleted" for anything but a format or profile change,
        // which was not true — editing a canvas margin changes page height, which changes the strip
        // height, which can change the slice *count*, leaving a tail of files the render then
        // removes. Saying so once is both honest and shorter than predicting which case applies.
        const QString consequence =
            tr("All slices will be regenerated in:\n%1\n\n"
               "Any previous output files the new settings no longer produce will be deleted.")
                .arg(QString::fromStdString(project.getOutputDirectory()));

        // A single render asks every time; a batch asks at most once (see ConfigChangePolicy).
        bool proceed = true;
        switch (m_configChangePolicy) {
        case ConfigChangePolicy::AskPerProject: {
            const auto ret = QMessageBox::warning(
                this, tr("Settings changed since the last render"),
                tr("\"%1\" no longer matches the settings it was rendered with.\n\n%2\n\n"
                   "Continue?")
                    .arg(name, consequence),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
            proceed = (ret == QMessageBox::Yes);
            break;
        }
        case ConfigChangePolicy::AskOnceForBatch: {
            // First project in the sweep that actually needs confirming — the answer
            // then stands for the rest, so the user is asked once, not once per project.
            const auto ret = QMessageBox::warning(
                this, tr("Settings changed since the last render"),
                tr("\"%1\" no longer matches the settings it was rendered with.\n\n%2\n\n"
                   "This answer applies to every project in this refresh.\n\nContinue?")
                    .arg(name, consequence),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
            proceed = (ret == QMessageBox::Yes);
            m_configChangePolicy = proceed ? ConfigChangePolicy::AlreadyConfirmed
                                           : ConfigChangePolicy::DeclineAll;
            break;
        }
        case ConfigChangePolicy::AlreadyConfirmed:
            proceed = true;
            break;
        case ConfigChangePolicy::DeclineAll:
            proceed = false;
            break;
        }

        if (!proceed) {
            m_batchSkipReason = tr("configuration changed, re-render declined");
            setProjectStatus(tr("Render cancelled."));
            renderNotStarted(projectIndex);
            return;
        }
        // Remember the old output files so we can delete the orphans on success.
        m_renderOrphanDir = QString::fromStdString(project.getOutputDirectory());
        for (const auto &of : project.getOutputImages())
            m_renderOrphanCandidates << QString::fromStdString(of.fileName);
    }

    const QString outDir = QString::fromStdString(project.getOutputDirectory());
    if (!QDir().mkpath(outDir)) {
        m_batchSkipReason = tr("cannot create output directory");
        setActionStatus(name, tr("Failed"));
        setProjectStatus(tr("Cannot create output directory:\n%1").arg(outDir));
        renderNotStarted(projectIndex);
        return;
    }
    m_lastRenderOutputDir = outDir; // for the log's "Open output folder" action (last render wins)

    // Decide full vs partial re-render. When every input is Processed but some
    // outputs are Missing/Modified, only those slices need regenerating. A config
    // change invalidates every slice, so it always forces a full render.
    std::unordered_set<std::string> onlySlices;
    if (!configChanged && project.inputsAllProcessed()) {
        const auto names = project.dirtyOutputNames();
        onlySlices.insert(names.begin(), names.end());
    }

    // --- launch the worker on its own thread, with snapshot copies ---
    auto *worker = new RenderWorker(
        project.inputsInOrder(),           // strip is built in `order` sequence, not vector order
        resolveOutputProfileFor(project),  // copy
        m_workspace.canvasProfiles(),      // copy
        project.canvasProfileIds(),        // copy
        outDir.toStdString(),
        m_cancelToken);
    if (!onlySlices.empty())
        worker->setOnlySlices(std::move(onlySlices));
    // Pre-warm the output thumbnails during the render, from the in-RAM slices, so each output tile is a
    // cache hit and never re-reads a slice the render is still writing (the read/write race). The dir is
    // the same .platemaker-cache the tiles read from; empty when no workspace is open (no warming then).
    worker->setThumbnailCacheDir(workspaceCacheDir().toStdString());
    // Optional render-time processing steps, copied from the project into the worker.
    worker->setColourCorrection(project.colourCorrection);
    worker->setStripOverlays(project.getStripOverlays(), project.getOverlayGroups());
    auto *thread = new QThread(this);
    worker->moveToThread(thread);
    m_renderWorker = worker;
    m_renderThread = thread;

    connect(thread, &QThread::started,         worker, &RenderWorker::process);
    connect(worker, &RenderWorker::progress,   this,   &MainWindow::onRenderProgress);
    connect(worker, &RenderWorker::log,        this,   &MainWindow::onRenderLog);
    connect(worker, &RenderWorker::sliceSaved, this,   &MainWindow::onRenderSliceSaved);
    connect(worker, &RenderWorker::inputStatus,this,   &MainWindow::onRenderInput);
    connect(worker, &RenderWorker::finished,   this,   &MainWindow::onRenderFinished);
    connect(worker, &RenderWorker::finished,   thread, &QThread::quit);
    connect(thread, &QThread::finished,        worker, &QObject::deleteLater);
    connect(thread, &QThread::finished,        thread, &QObject::deleteLater);

    // --- enter rendering UI state ---
    setActionStatus(name, tr("Processing"));
    setProjectStatus(tr("Rendering…"));
    // A batch owns the log for its whole run (cleared once in onRefreshAllProjects),
    // so clearing per project would wipe the record of everything rendered before this
    // one. A single render still starts from a clean log.
    if (m_batchTotal == 0)
        ui->treeWidgetActionLogs->clear();
    else
        logAction(LogLevel::Section, tr("── %1 ──").arg(name));
    setProgressValue(0, false);

    m_renderTimer.start(); // wall-clock for this render's action-log summary
    thread->start();
}

void MainWindow::cancelRender()
{
    // Skip if no render is in progress. Otherwise, signal the worker to cancel and update the UI.
    if (!m_rendering) return;
    m_cancelToken.cancel();
    m_preflightCheck.cancel();   // while the files are still being looked at; a no-op once rendering
    setProjectStatus(tr("Cancelling…"));
    setStopEnabled(false);
}

void MainWindow::deleteOrphanedOutputs(const Platemaker::Models::ProjectItem &project)
{
    // Names the new render produced — anything in the old set but not here is an
    // orphan to remove (e.g. old-format files after a PNG→JPEG switch).
    QSet<QString> produced;
    for (const auto &of : project.getOutputImages())
        produced.insert(QString::fromStdString(of.fileName));

    // Delete any orphaned output files that the new render no longer produces. Only
    // candidates the user confirmed via the cleanup prompt are removed.
    QDir dir(m_renderOrphanDir);
    int removed = 0;
    // std::as_const picks the const begin(): Qt containers are implicitly shared, and
    // iterating a non-const one calls detach(), silently deep-copying when shared.
    // Fixes warning: c++11 range-loop might detach Qt container (QStringList) [clazy-range-loop-detach]
    for (const QString &fileName : std::as_const(m_renderOrphanCandidates)) {
        if (produced.contains(fileName)) continue;
        if (QFile::remove(dir.filePath(fileName))) {
            ++removed;
            logAction(LogLevel::Info, tr("Removed stale output: %1").arg(fileName));
        }
    }
    if (removed > 0)
        logAction(LogLevel::Info,
            tr("Cleaned up %1 stale output file(s) from the previous configuration.")
                .arg(removed));
}

void MainWindow::onRenderProgress(int done, int total, QString sliceName)
{
    // Update the progress bar value based on the number of slices processed so far.
    Q_UNUSED(sliceName);
    m_renderDone  = done;
    m_renderTotal = total;
    setProgressValue(total > 0 ? qRound(done * 100.0 / total) : 0, false);
}

void MainWindow::onRenderLog(int level, QString message)
{
    // Log a message from the rendering process: the lib's 0 / 1 / 2 are info, warning and error.
    logAction(level == 2 ? LogLevel::Error : level == 1 ? LogLevel::Warning : LogLevel::Info, message);
}

void MainWindow::logAction(LogLevel level, const QString &message)
{
    QTreeWidget *log = ui->treeWidgetActionLogs;
    // Follow the end only when the user was already there, not when they scrolled up to read.
    const QScrollBar *sb = log->verticalScrollBar();
    const bool atEnd = sb->value() == sb->maximum();

    auto *row = new QTreeWidgetItem(log);
    row->setData(0, Qt::UserRole, static_cast<int>(level));
    row->setText(1, message);
    row->setToolTip(1, message);
    switch (level) {
    case LogLevel::Info:    row->setIcon(0, QIcon(QStringLiteral(":/icons/log/info.svg")));    break;
    case LogLevel::Warning: row->setIcon(0, QIcon(QStringLiteral(":/icons/log/warning.svg"))); break;
    case LogLevel::Error:   row->setIcon(0, QIcon(QStringLiteral(":/icons/log/error.svg")));   break;
    case LogLevel::Section: {
        QFont bold = row->font(1);
        bold.setBold(true);
        row->setFont(1, bold);
        break;
    }
    }
    if (atEnd) log->scrollToItem(row);
}

QString MainWindow::actionLogText(QList<QTreeWidgetItem *> rows) const
{
    const QTreeWidget *log = ui->treeWidgetActionLogs;
    if (rows.isEmpty()) {
        for (int i = 0; i < log->topLevelItemCount(); ++i) rows << log->topLevelItem(i);
    } else {
        // A selection lists rows in the order they were picked; a log reads in the order it was written.
        std::sort(rows.begin(), rows.end(), [log](QTreeWidgetItem *a, QTreeWidgetItem *b) {
            return log->indexOfTopLevelItem(a) < log->indexOfTopLevelItem(b);
        });
    }
    QStringList lines;
    for (const QTreeWidgetItem *row : std::as_const(rows)) {
        const auto level = static_cast<LogLevel>(row->data(0, Qt::UserRole).toInt());
        const QString tag = level == LogLevel::Error   ? QStringLiteral("[error] ")
                          : level == LogLevel::Warning ? QStringLiteral("[warn] ")
                                                       : QString{};
        lines << tag + row->text(1);
    }
    return lines.join('\n');
}

void MainWindow::persistRenderLog()
{
    // Auto-save the finished run's log next to the workspace so it survives exit — and keep the last
    // few runs (not just the latest), so an environmental failure's log is not overwritten by whatever
    // the user renders next; those Io / "Unverified after render" faults may not reproduce, making the
    // log the only forensic record. No workspace → nowhere to write. Best-effort: a filesystem hiccup
    // must never disturb a completed render, so failures are swallowed.
    const QString cache = workspaceCacheDir();
    if (cache.isEmpty()) return;

    const QString logsDir = cache + "/logs";
    if (!QDir().mkpath(logsDir)) return;

    // The timestamped name sorts chronologically, so the newest file is "the previous render".
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QFile file(logsDir + "/render-" + stamp + ".log");
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        file.write(actionLogText().toUtf8());
    file.close();

    // Prune to the newest k_maxRenderLogs (QDir::Name sorts the timestamped names oldest-first).
    const QStringList logs = QDir(logsDir).entryList({QStringLiteral("render-*.log")},
                                                     QDir::Files, QDir::Name);
    for (qsizetype i = 0; i < logs.size() - k_maxRenderLogs; ++i)
        QFile::remove(logsDir + '/' + logs.at(i));
}

QString MainWindow::humanReadableDuration(qint64 ms)
{
    if (ms < 1000)
        return QStringLiteral("%1 ms").arg(ms);
    const double s = ms / 1000.0;
    if (s < 60.0)
        return QStringLiteral("%1 s").arg(s, 0, 'f', 1);           // e.g. "3.2 s"
    const qint64 totalSec = (ms + 500) / 1000;                     // round to nearest second
    return QStringLiteral("%1 m %2 s")
        .arg(totalSec / 60)
        .arg(totalSec % 60, 2, 10, QChar('0'));                    // e.g. "1 m 05 s"
}

QStringList MainWindow::renderSummaryLines(const Platemaker::Models::ProjectItem &project,
                                           qint64 elapsedMs) const
{
    const auto &outputs = project.getOutputImages();
    const QString outDir = QString::fromStdString(project.getOutputDirectory());

    // One disk pass: total size + the heaviest slice (name + size).
    qint64  totalBytes   = 0;
    qint64  heaviestSize = -1;
    QString heaviestName;
    for (const auto &of : outputs) {
        const QString fileName = QString::fromStdString(of.fileName);
        const QFileInfo fi(outDir + '/' + fileName);
        if (!fi.exists())
            continue;
        const qint64 sz = fi.size();
        totalBytes += sz;
        if (sz > heaviestSize) {
            heaviestSize = sz;
            heaviestName = fileName;
        }
    }

    // Traditional format + 1 decimal → "18.4 MB" (not the default "18.42 MiB").
    const auto fmt = [](qint64 bytes) {
        return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
    };

    QStringList lines;
    lines << tr("Output: %1 slice(s) — from %2 input(s) in %3")
                 .arg(static_cast<qulonglong>(outputs.size()))
                 .arg(static_cast<qulonglong>(project.getInputImages().size()))
                 .arg(humanReadableDuration(elapsedMs));
    if (heaviestSize >= 0) // at least one slice on disk
        lines << tr("The heaviest slice: %1 (%2)").arg(heaviestName, fmt(heaviestSize));
    lines << tr("Output total size: %1").arg(fmt(totalBytes));
    return lines;
}

void MainWindow::onActionLogContextMenu(const QPoint &pos)
{
    // Built from scratch (not createStandardContextMenu, which carries a never-enabled "Copy Link
    // Location") so the menu holds exactly what the log needs. No toolbar buttons — everything is here.
    auto *log = ui->treeWidgetActionLogs;
    QMenu menu(this);

    QAction *copyAct = named(menu.addAction(tr("Copy")), "copy");
    copyAct->setEnabled(!log->selectedItems().isEmpty());
    connect(copyAct, &QAction::triggered, this,
            [this, log] { QApplication::clipboard()->setText(actionLogText(log->selectedItems())); });

    const bool hasText = log->topLevelItemCount() > 0;

    QAction *copyAllAct = named(menu.addAction(tr("Copy all")), "copyAll");
    copyAllAct->setEnabled(hasText);
    connect(copyAllAct, &QAction::triggered, this,
            [this] { QApplication::clipboard()->setText(actionLogText()); });

    QAction *selectAllAct = named(menu.addAction(tr("Select all")), "selectAll");
    selectAllAct->setEnabled(hasText);
    connect(selectAllAct, &QAction::triggered, log, &QTreeWidget::selectAll);

    menu.addSeparator();

    // Jump to the render's output folder, and to the saved-logs folder (handy for grabbing the log if
    // something crashed). Both open the platform file manager; disabled when the target isn't there.
    QAction *openOutAct = named(menu.addAction(tr("Open output folder")), "openOutputFolder");
    openOutAct->setEnabled(!m_lastRenderOutputDir.isEmpty()
                           && QFileInfo(m_lastRenderOutputDir).isDir());
    connect(openOutAct, &QAction::triggered, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_lastRenderOutputDir));
    });

    // Where the files an open tidies away go — the Recycle Bin, which is also where they come back from.
    // Measured: on the Google Drive G: too, moveToTrash() lands them in the ordinary Recycle Bin. Always
    // offered: opening the Recycle Bin is harmless whether or not anything was just put there.
    QAction *showTrashAct = named(menu.addAction(tr("Show Recycle Bin")), "showRecycleBin");
    connect(showTrashAct, &QAction::triggered, this, [] {
#ifdef Q_OS_WIN
        QProcess::startDetached(QStringLiteral("explorer.exe"), {QStringLiteral("shell:RecycleBinFolder")});
#else
        QDesktopServices::openUrl(QUrl(QStringLiteral("trash:///")));
#endif
    });

    const QString logsDir = workspaceCacheDir().isEmpty()
        ? QString{} : workspaceCacheDir() + "/logs";
    QAction *openLogsAct = named(menu.addAction(tr("Open log folder")), "openLogFolder");
    openLogsAct->setEnabled(!logsDir.isEmpty() && QFileInfo(logsDir).isDir());
    connect(openLogsAct, &QAction::triggered, this, [logsDir] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(logsDir));
    });

    menu.addSeparator();

    QAction *saveAct = named(menu.addAction(tr("Save log as…")), "saveLogAs");
    saveAct->setEnabled(hasText);
    connect(saveAct, &QAction::triggered, this, [this] {
        const QString stem = m_workspacePath.isEmpty()
            ? QStringLiteral("render")
            : QFileInfo(m_workspacePath).baseName();
        const QString dir = defaultDialogDir();
        const QString suggested = (dir.isEmpty() ? QString{} : dir + '/') + stem + "-render.log";
        const QString path = QFileDialog::getSaveFileName(
            this, tr("Save Render Log"), suggested,
            tr("Log files (*.log);;Text files (*.txt);;All files (*)"));
        if (path.isEmpty()) return;
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            file.write(actionLogText().toUtf8());
        else
            QMessageBox::warning(this, tr("Save Render Log"),
                                 tr("Could not write the log to:\n%1").arg(path));
    });

    QAction *clearAct = named(menu.addAction(tr("Clear log")), "clearLog");
    clearAct->setEnabled(hasText);
    connect(clearAct, &QAction::triggered, log, &QTreeWidget::clear);

    menu.exec(log->viewport()->mapToGlobal(pos));
}

void MainWindow::onRenderSliceSaved(int index, QString name, QString fullPath)
{
    // Called when a slice has been saved during rendering. Replace the output tile at row `index`
    // in the corresponding Project widget (positional, so a format/count change doesn't leave a
    // stale tile behind).
    if (auto *pw = projectWidget(m_renderProjectIndex))
        pw->setOutputTile(index, name, fullPath);
}

void MainWindow::onRenderInput(QString path, int status)
{
    // Live per-input feedback during phase 1 (strip building), before any slice exists. Map the
    // lib's Core::InputStatus to the tile's FileStatus: appended pages go green immediately; a page
    // rendered implicitly (no canvas profile — no margins) goes cyan "Processed (no canvas profile)";
    // and a page the render leaves out (missing / load error) shows as Skipped (violet) rather than
    // staying Pending until the run ends. The finish populate() keeps these — applyProcessingResults()
    // records the same outcome in the model (Processed with an empty canvasProfileId, or Skipped).
    using Platemaker::Core::InputStatus;
    using Platemaker::Models::FileStatus;

    FileStatus fs         = FileStatus::Processed;
    bool       noProfile  = false;
    switch (static_cast<InputStatus>(status)) {
        // A plain Appended page had a profile applied — unless the workspace has no canvas profiles at
        // all (quick-start), in which case nothing could have matched and it too was rendered without
        // one. This mirrors the persisted colouring, which keys off an empty canvasProfileId.
        case InputStatus::Appended:
            fs        = FileStatus::Processed;
            noProfile = m_workspace.canvasProfiles().empty();
            break;
        case InputStatus::AppendedWithoutProfile:   // fallthrough
        case InputStatus::AppendedProfileNotLinked:
            fs        = FileStatus::Processed;
            noProfile = true;
            break;
        case InputStatus::SkippedMissing:           fs = FileStatus::Missing; break;
        case InputStatus::SkippedNoProfile:         // fallthrough (retained, no longer emitted)
        case InputStatus::SkippedProfileNotLinked:  // fallthrough (retained, no longer emitted)
        case InputStatus::SkippedError:             fs = FileStatus::Skipped; break;
    }

    if (auto *pw = projectWidget(m_renderProjectIndex))
        pw->setInputTileStatus(path, fs, noProfile);
}

void MainWindow::onRenderFinished()
{
    // snapshot before m_renderWorker is nulled below
    const auto &outcome = m_renderWorker->outcome();
    const bool partial  = m_renderWorker->isPartial();
    const int idx = m_renderProjectIndex;

    // Copied out because the batch hook at the end runs after the render state
    // (and the worker pointer) has been reset.
    const bool renderFailed    = outcome.failed;
    const bool renderCancelled = outcome.cancelled;

    // Inputs the render produced output for but could not hash afterwards (locked / permission /
    // offline). applyProcessingResults() returns these; the model marks them FileStatus::Error so they
    // are not silently reprocessed forever. Surfaced in the status section below.
    QStringList postRenderUnverified;

    // Set if applying results to the model threw unexpectedly (a bug / out-of-memory). This runs on the
    // GUI thread, where an escaping exception would propagate into Qt's event loop and terminate the app,
    // so it is caught, logged, and turned into a Failed status the user can report.
    QString applyError;

    // Update the UI and project state based on the outcome of the rendering process.
    QString name;
    if (idx >= 0 && idx < static_cast<int>(m_workspace.projectItems.size())) {
        auto &project = m_workspace.projectItems[static_cast<std::size_t>(idx)];
        name = QString::fromStdString(project.name);

        // Apply the processing results to the project if the render was successful and not cancelled.
        try {
        if (!outcome.failed && !outcome.cancelled) {
            if (partial) {
                // Only the dirty slices were regenerated; refresh just those.
                Platemaker::Infrastructure::ProjectEditor{project}.applyPartialResults(outcome.records);
            } else {
                const QString ts = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
                // appliedProfiles records which canvas profile each page was rendered
                // with, so a later edit to that profile (margins, canvas size) is
                // detectable — neither the input nor the output file changes when a
                // profile is edited, so no hash would ever notice.
                const auto perr = Platemaker::Infrastructure::ProjectEditor{project}.applyProcessingResults(
                    outcome.records, outcome.appliedProfiles, outcome.skippedPages,
                    m_workspace.canvasProfiles(),
                    project.getOutputDirectory(), ts.toStdString());
                for (const auto& e : perr)
                    postRenderUnverified << QString::fromStdString(e.file);

                // Delete outputs the new configuration no longer produces (e.g. the
                // old-format files after a PNG→JPEG switch). Only candidates the user
                // confirmed via the cleanup prompt are removed.
                if (!m_renderOrphanCandidates.isEmpty())
                    deleteOrphanedOutputs(project);
            }
            // Record the configuration that produced these outputs so a later
            // format/size/quality change is detected as stale.
            project.outputSignature =
                Platemaker::Models::outputProfileSignature(resolveOutputProfileFor(project));
            // Same for the optional processing steps: stamp the signature of the CC/overlay config that
            // produced these outputs, so a later enable/disable/tweak is detected as stale (Axis D).
            project.processingSignature =
                Platemaker::Models::processingConfigSignature(project.colourCorrection, project.getStripOverlays(),
                                                              project.getOverlayGroups());
            setDirty(true);
            // Repopulate both lists, not just the outputs: applyProcessingResults() also
            // moves the inputs back to Processed (and clears their out-of-sync marks), so
            // refreshing only the outputs would leave the input tiles stuck amber until
            // something else happened to repopulate them.
            if (auto *pw = projectWidget(idx)) pw->populate();
        } else if (outcome.cancelled && !outcome.records.empty()) {
            // Cancelling stops the pipeline between slices, but the ones already written
            // are on disk and `records` describes them. Without this the model would keep
            // their old hashes and out-of-sync status, so finished work would look
            // untouched — and the next render would redo it.
            //
            // applyPartialResults() updates exactly those outputs and leaves the rest, so
            // the unrendered slices stay flagged. Inputs are deliberately not marked
            // Processed: the run did not finish, so the project still needs a full pass.
            Platemaker::Infrastructure::ProjectEditor{project}.applyPartialResults(outcome.records);
            setDirty(true);
            if (auto *pw = projectWidget(idx)) pw->populate();
        }
        } catch (const std::exception& e) {
            applyError = tr("Internal error while applying results: %1").arg(QString::fromUtf8(e.what()));
        } catch (...) {
            applyError = tr("Internal error while applying results (non-standard exception).");
        }
    }

    //--- reset render state ---
    m_renderOrphanCandidates.clear();
    m_renderOrphanDir.clear();

    // Update the UI based on the outcome of the rendering process.
    //
    // The status browsers are overwritten by whatever runs next (the following project
    // in a batch, say), so each outcome is also appended to the action log — that is the
    // only place a finished run leaves a durable record of which project ended how.
    if (outcome.failed) {
        const QString why = outcome.error
            ? QString::fromStdString(outcome.error->message)
            : tr("Unknown error");
        setActionStatus(name, tr("Failed"));
        setProgressValue(ui->progressBar->value(), true);   // freeze at %, recolour red
        // Keep the status line short and consistent with the other outcomes; the full lib error
        // (which can be several lines — a vips write failure, say) goes to the action log below.
        setProjectStatus(tr("Render failed — see the action log."));
        logAction(LogLevel::Error, tr("FAILED %1 — %2").arg(name, why));
    } else if (outcome.cancelled) {
        setActionStatus(name, tr("Require action"));
        setProjectStatus(tr("Render cancelled (partial output kept)."));
        logAction(LogLevel::Warning,
            tr("Cancelled %1 (partial output kept).").arg(name));
    } else if (!outcome.skippedPages.empty()) {
        setActionStatus(name, tr("Require action"));
        setProjectStatus(tr("Finished with %1 skipped page(s).")
                             .arg(outcome.skippedPages.size()));
        logAction(LogLevel::Warning,
            tr("Finished %1 with %2 skipped page(s).")
                .arg(name).arg(outcome.skippedPages.size()));
    } else {
        setActionStatus(name, tr("Finished"));
        setProjectStatus(tr("Render finished."));
        logAction(LogLevel::Info, tr("Finished %1.").arg(name));
    }

    // Rendered but unverifiable inputs (now FileStatus::Error): the render succeeded, so this is not a
    // failure, but the user should know which files couldn't be checked. Overrides the status to
    // "Require action" and logs each one. Orthogonal to the branches above (can co-occur with skips).
    if (!postRenderUnverified.isEmpty()) {
        setActionStatus(name, tr("Require action"));
        setProjectStatus(tr("%1 input(s) could not be verified after render (check file access).")
                             .arg(postRenderUnverified.size()));
        for (const QString& f : postRenderUnverified)
            logAction(LogLevel::Warning, tr("Unverified after render: %1").arg(f));
    }

    // An exception while applying results is a bug, not a normal outcome — surface it as a failure with
    // the diagnostic in the action log (worth attaching to an issue). Wins over the branches above.
    if (!applyError.isEmpty()) {
        setActionStatus(name, tr("Failed"));
        setProjectStatus(tr("Render failed — see the action log."));
        logAction(LogLevel::Error, tr("FAILED %1 — %2").arg(name, applyError));
    }

    // One-line "what this run produced" summary — only on a successful render (not failed / cancelled /
    // apply-error), and for each project in a batch. Appended before the reset + persistRenderLog() tail,
    // so it is part of the saved log too.
    if (!outcome.failed && !outcome.cancelled && applyError.isEmpty()
        && idx >= 0 && idx < static_cast<int>(m_workspace.projectItems.size())) {
        const QStringList summary = renderSummaryLines(
            m_workspace.projectItems[static_cast<std::size_t>(idx)], m_renderTimer.elapsed());
        for (const QString &line : summary)
            logAction(LogLevel::Info, line);
    }

    // Update the UI and reset the render state.
    if (auto *pw = projectWidget(idx)) pw->setRendering(false);
    // If this project's strip editor is open, refresh it from whatever the run left on disk (a full,
    // partial or cancelled render all update the committed slices the editor shows).
    if (QDockWidget *sd = dockForStripEditor(idx)) refreshStripEditor(sd);
    refreshProjectTiles();   // rendered, or out of date, as the run left it
    setStopEnabled(false);

    m_rendering          = false;
    m_renderWorker       = nullptr;   // deleted via thread.finished → deleteLater
    m_renderThread       = nullptr;
    m_renderProjectIndex = -1;

    // A single render (not part of a batch) ends here — persist its log now. Batch runs persist once
    // in finishBatch() so the whole sweep is one file.
    if (m_batchTotal == 0)
        persistRenderLog();

    // --- batch continuation (F6) ---
    // Must come last: advanceBatch() calls startRender(), which bails out while
    // m_rendering is still true, so the reset above has to have happened first.
    if (m_batchTotal > 0) {
        if (renderCancelled) {
            m_batchSkipped << tr("%1 (%2)").arg(name, tr("cancelled"));
            cancelBatch();
            return;
        }

        if (renderFailed) {
            m_batchFailed << name;
            if (!batchShouldContinueAfterFailure(name)) {
                m_batchQueue.clear();
                finishBatch();
                return;
            }
        } else {
            m_batchOk << name;
        }

        advanceBatch();
    }
}
