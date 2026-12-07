// The chapters' manuscripts: read with the workspace, saved with it, carried by Save As, and watched for edits made in
// another program.

#include "mainwindow.hpp"
#include "ui_mainwindow.h"

#include "scripteditor.hpp"
#include "history.hpp"

#include <QDockWidget>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QTimer>
#include <QUndoGroup>
#include <QUndoStack>

namespace {

//! How long notifications are gathered before the files are looked at: Drive reports a save late, or twice.
constexpr int k_scriptSettleMs = 500;

QByteArray contentsOf(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

//! @p bytes beside @p file as a copy stamped now. @return The copy's path, or empty when it could not be written.
QString writeCopy(const QString& dir, const QString& file, const QByteArray& bytes)
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH-mm-ss"));
    QSaveFile     copy(QDir(dir).filePath(Script::copyName(file, stamp)));
    if (!copy.open(QIODevice::WriteOnly) || copy.write(bytes) != bytes.size() || !copy.commit())
        return {};
    return copy.fileName();
}

}  // namespace

/**
 * \brief A project's script, on the project's own history: undoing a reload puts the script back as it was, and an
 *        edit that changes both the strip and the script is one step.
 */
class MainWindow::ScriptScope : public ScopeOf<Script::Document>
{
public:
    ScriptScope(MainWindow& window, const QString& projectUid) : m_window(window), m_uid(projectUid) {}
    [[nodiscard]] QString id() const override { return QLatin1String(History::k_script); }

protected:
    [[nodiscard]] Script::Document state() const override { return m_window.m_scripts.document(m_uid); }
    void install(const Script::Document&, const Script::Document& to, const QVariant&) override
    {
        m_window.m_scripts.setDocument(m_uid, to);
        m_window.setDirty(m_window.isWorkspaceModified());
        m_window.refreshScriptEditor(m_window.dockForScriptEditor(m_window.projectIndexForUid(m_uid)));
    }

private:
    MainWindow& m_window;
    QString     m_uid;
};

void MainWindow::attachScript(History* history, const QString& projectUid)
{
    const auto scope = std::make_shared<ScriptScope>(*this, projectUid);
    history->add(scope.get());
    m_scriptScopes.insert(projectUid, scope);
}

QList<Script::Store::Project> MainWindow::scriptProjects() const
{
    QList<Script::Store::Project> out;
    for (const auto& p : m_workspace.projectItems)
        out.append({QString::fromStdString(p.uid), QString::fromStdString(p.name)});
    return out;
}

void MainWindow::loadScripts()
{
    m_scripts.clear();
    for (const QString& file : m_scripts.load(m_workspacePath, scriptProjects()))
        logAction(LogLevel::Warning, tr("Script could not be read: %1").arg(QDir::toNativeSeparators(file)));
    watchScripts();
}

bool MainWindow::saveScripts()
{
    const QStringList failed = m_scripts.save(m_workspacePath, scriptProjects());
    watchScripts();
    if (failed.isEmpty())
        return true;
    QStringList shown;
    for (const QString& file : failed)
        shown << QDir::toNativeSeparators(file);
    QMessageBox::warning(this, tr("Script not saved"),
                         tr("The workspace was saved, but not these scripts:\n%1").arg(shown.join(QLatin1Char('\n'))));
    return false;
}

void MainWindow::watchScripts()
{
    if (!m_scriptWatcher) {
        m_scriptWatcher = new QFileSystemWatcher(this);
        m_scriptSettle  = new QTimer(this);
        m_scriptSettle->setSingleShot(true);
        m_scriptSettle->setInterval(k_scriptSettleMs);
        connect(m_scriptSettle, &QTimer::timeout, this, &MainWindow::checkScriptsOnDisk);
        const auto settle = [this] { m_scriptSettle->start(); };   // each notification restarts the wait
        connect(m_scriptWatcher, &QFileSystemWatcher::fileChanged, this, settle);
        connect(m_scriptWatcher, &QFileSystemWatcher::directoryChanged, this, settle);
    }
    const QStringList watched = m_scriptWatcher->files() + m_scriptWatcher->directories();
    if (!watched.isEmpty())
        m_scriptWatcher->removePaths(watched);
    if (m_workspacePath.isEmpty())
        return;

    // The workspace's folder too: it tells when `scripts/` is made.
    QStringList paths{QFileInfo(m_workspacePath).absolutePath()};
    const QString dir = Script::scriptsDir(m_workspacePath);
    if (QFileInfo::exists(dir))
        paths << dir;
    for (const auto& p : scriptProjects()) {
        const QString file = m_scripts.pathOf(m_workspacePath, p.uid);
        if (!file.isEmpty() && QFileInfo::exists(file))
            paths << file;
    }
    m_scriptWatcher->addPaths(paths);
}

void MainWindow::checkScriptsOnDisk()
{
    if (m_workspacePath.isEmpty())
        return;
    const QString dir = Script::scriptsDir(m_workspacePath);
    for (int index = 0; index < static_cast<int>(m_workspace.projectItems.size()); ++index) {
        const auto&   project = m_workspace.projectItems[static_cast<std::size_t>(index)];
        const QString uid     = QString::fromStdString(project.uid);
        const QString file    = Script::findFile(dir, uid, Script::fileName(QString::fromStdString(project.name), uid));
        if (file.isEmpty())
            continue;   // a file deleted outside: the script stays, and the next save writes it again
        if (const QDockWidget *dock = dockForScriptEditor(index)) {
            const auto *editor = qobject_cast<ScriptEdit::Editor *>(dock->widget());
            if (editor && editor->editing()) {
                m_scriptSettle->start();   // never under the author's hands: looked at again after the pause
                continue;
            }
        }
        const QByteArray bytes = contentsOf(QDir(dir).filePath(file));

        const auto reload = [&] {
            historyFor(index)->edit(tr("Script changed on disk"), {{History::k_script}},
                                    [&] { m_scripts.reload(uid, file, bytes); });
            refreshScriptEditor(dockForScriptEditor(index));
        };
        switch (m_scripts.onDisk(uid, bytes)) {
        case Script::Store::OnDisk::Same:
            break;
        case Script::Store::OnDisk::Reload:
            reload();
            logAction(LogLevel::Info, tr("Script changed on disk, read again: %1").arg(QDir::toNativeSeparators(file)));
            break;
        case Script::Store::OnDisk::Conflict: {
            QMessageBox box(QMessageBox::Question, tr("Script changed on disk"),
                            tr("The script of \"%1\" was changed in another program, and it has changes here that "
                               "are not saved. Which one do you keep?")
                                .arg(QString::fromStdString(project.name)),
                            QMessageBox::NoButton, this);
            box.setInformativeText(tr("The other one is saved beside it as a copy, so nothing is lost."));
            QPushButton* const mine   = box.addButton(tr("Keep the one here"), QMessageBox::AcceptRole);
            QPushButton* const theirs = box.addButton(tr("Take the file"), QMessageBox::DestructiveRole);
            box.setDefaultButton(mine);
            box.exec();
            if (box.clickedButton() == theirs) {
                const QString copy = writeCopy(dir, file, Script::write(m_scripts.document(uid)));
                if (!copy.isEmpty()) {
                    reload();
                } else {
                    QMessageBox::warning(this, tr("Script changed on disk"),
                                         tr("The copy could not be written, so the script here was kept."));
                    m_scripts.acknowledge(uid, bytes);
                }
            } else {
                // The file's version is kept as a copy; what is on disk is now known, so it is not asked again.
                if (writeCopy(dir, file, bytes).isEmpty())
                    logAction(LogLevel::Warning, tr("The changed script could not be copied: %1")
                                                     .arg(QDir::toNativeSeparators(file)));
                m_scripts.acknowledge(uid, bytes);
            }
            break;
        }
        }
    }
    setDirty(isWorkspaceModified());
    watchScripts();
}

Script::Strip MainWindow::scriptStripOf(int projectIndex, QStringList *fileNames) const
{
    Script::Strip strip;
    if (projectIndex < 0 || projectIndex >= static_cast<int>(m_workspace.projectItems.size()))
        return strip;
    for (const auto &input : m_workspace.projectItems[static_cast<std::size_t>(projectIndex)].inputsInOrder()) {
        strip.pages << QString::fromStdString(input.uid);
        if (fileNames)
            *fileNames << QFileInfo(QString::fromStdString(input.filePath)).fileName();
    }
    // The words come with the strip editor's side of the diff: the standalone editor compares no text.
    return strip;
}

QDockWidget *MainWindow::dockForScriptEditor(int modelIndex) const
{
    const QString uid = projectUidAt(modelIndex);
    if (uid.isEmpty())
        return nullptr;
    for (QDockWidget *dock : m_openScriptDocks)
        if (dock->property("projectUid").toString() == uid)
            return dock;
    return nullptr;
}

void MainWindow::refreshScriptEditor(QDockWidget *dock)
{
    auto *editor = dock ? qobject_cast<ScriptEdit::Editor *>(dock->widget()) : nullptr;
    const int idx = projectIndexOf(dock);
    if (!editor || idx < 0)
        return;
    QStringList         files;
    const Script::Strip strip  = scriptStripOf(idx, &files);
    const QString       uid    = dock->property("projectUid").toString();
    Script::Document    script = m_scripts.document(uid);
    // Shown as it follows the strip's pages; stored so only when the author edits it, so opening the editor writes
    // no file.
    Script::follow(script, strip);
    editor->setScript(script, strip, files, m_scripts.has(uid));
}

void MainWindow::openScriptEditorDock(int projectIndex)
{
    if (projectIndex < 0 || projectIndex >= static_cast<int>(m_workspace.projectItems.size()))
        return;
    if (QDockWidget *existing = dockForScriptEditor(projectIndex)) {
        existing->show();
        existing->raise();
        refreshScriptEditor(existing);
        return;
    }

    const QString projectUid = projectUidAt(projectIndex);
    auto *dock = new QDockWidget(this);
    dock->setWindowTitle(scriptDockTitle(QString::fromStdString(
        m_workspace.projectItems[static_cast<std::size_t>(projectIndex)].name)));
    dock->setProperty("projectUid", projectUid);
    dock->setObjectName(QStringLiteral("script:") + projectUid);
    dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable |
                      QDockWidget::DockWidgetFloatable);
    dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::TopDockWidgetArea | Qt::BottomDockWidgetArea);

    auto *editor = new ScriptEdit::Editor(dock);
    // An edit is one step of the project's history, so Ctrl+Z in either editor undoes it in order.
    connect(editor, &ScriptEdit::Editor::edited, this,
            [this, projectUid](const Script::Document &script, const QString &undoText) {
        const int idx = projectIndexForUid(projectUid);
        if (idx < 0)
            return;   // the project was removed: nothing left to edit
        historyFor(idx)->edit(undoText, {{History::k_script}}, [&] { m_scripts.setDocument(projectUid, script); });
        setDirty(isWorkspaceModified());
    });
    // A script is made only when the author asks: one page-box per strip page, as one undoable step.
    connect(editor, &ScriptEdit::Editor::createRequested, this, [this, projectUid] {
        const int idx = projectIndexForUid(projectUid);
        if (idx < 0)
            return;
        Script::Document script;
        Script::follow(script, scriptStripOf(idx));
        historyFor(idx)->edit(tr("Create script"), {{History::k_script}},
                              [&] { m_scripts.setDocument(projectUid, script); });
        setDirty(isWorkspaceModified());
        refreshScriptEditor(dockForScriptEditor(idx));
    });
    dock->setWidget(editor);
    installDockTitleBar(dock);

    // Looking at a script is looking at its chapter: its history is the one Ctrl+Z targets.
    connect(dock, &QDockWidget::visibilityChanged, this, [this, dock](bool visible) {
        const int idx = projectIndexOf(dock);
        if (!visible) {
            if (idx == m_activeProjectIndex)
                retargetActiveProject(idx);
            return;
        }
        if (idx < 0 || idx >= int(m_workspace.projectItems.size()))
            return;
        m_undoGroup->setActiveStack(historyFor(idx)->stack());
        m_activeProjectIndex = idx;
        refreshProjectActions();
        retargetStatusAdvisories();
    });

    tabifyDockWidget(ui->dockWidgetWorkspace, dock);
    m_openScriptDocks.append(dock);
    refreshScriptEditor(dock);
    dock->show();
    dock->raise();
    wireDockTabBars();
}
