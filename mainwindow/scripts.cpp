// The chapters' manuscripts: read with the workspace, saved with it, carried by Save As, and watched for edits made in
// another program.

#include "mainwindow.hpp"

#include "history.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QTimer>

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
        const QByteArray bytes = contentsOf(QDir(dir).filePath(file));

        const auto reload = [&] {
            historyFor(index)->edit(tr("Script changed on disk"), {{History::k_script}},
                                    [&] { m_scripts.reload(uid, file, bytes); });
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
