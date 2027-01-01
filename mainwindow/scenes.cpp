// The workspace's 3D scenes: the folder they are kept in, and adding one (widgets/storyboard/scenestore.hpp shows them).

#include "mainwindow.hpp"

#include "behindprogress.hpp"
#include "pagefiles.hpp"
#include "scenestore.hpp"
#include "storyboardpage.hpp"
#include "workspacefolder.hpp"

#include <glbsketch/scene.hpp>

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QStatusBar>

#include <stdexcept>

QString MainWindow::scenesFolder() const
{
    return m_workspacePath.isEmpty() ? QString() : QDir(QFileInfo(m_workspacePath).absolutePath()).filePath(Storyboard::k_scenesFolder);
}

SceneStore &MainWindow::scenes()
{
    if (!m_scenes)
        m_scenes = new SceneStore(this);
    m_scenes->setFolder(scenesFolder());
    return *m_scenes;
}

void MainWindow::addScene(StoryboardPage *storyboard, int panel)
{
    if (m_workspacePath.isEmpty()) {
        QMessageBox::information(this, tr("Add scene"), tr("Save the workspace first: scenes are kept in a folder beside it."));
        return;
    }
    if (!canWriteWorkspace())
        return;
    const QString picked = QFileDialog::getOpenFileName(this, tr("Add scene"), defaultDialogDir(), tr("3D scenes (*.glb)"));
    if (picked.isEmpty())
        return;

    const QString folder = scenesFolder();
    QString       name   = QFileInfo(picked).fileName();
    if (QFileInfo(picked).absoluteDir() != QDir(folder)) {
        const Outcome out = behindProgress(this, tr("Adding %1…").arg(name), [&](const Progress &, const Platemaker::Infrastructure::CancellationToken *) {
            QFile file(picked);
            if (!file.open(QIODevice::ReadOnly))
                throw std::runtime_error(file.errorString().toStdString());
            const QByteArray bytes = file.readAll();
            static_cast<void>(Storyboard::readScene(bytes));   // one that cannot be shown is not added
            const auto copied = [&] { return copyUnlessIdentical(picked, QDir(folder).filePath(name)); };
            if (!QDir().mkpath(folder))
                throw std::runtime_error(tr("The scenes folder cannot be made.").toStdString());
            if (!copied()) {   // another scene of that name stays, and this one is put beside it
                name = Storyboard::freeBeside(folder, name);
                if (!copied())
                    throw std::runtime_error(tr("It cannot be copied into the scenes folder.").toStdString());
            }
            return true;
        });
        if (!out.error.isEmpty())
            QMessageBox::warning(this, tr("Add scene"), tr("%1 was not added. %2").arg(QFileInfo(picked).fileName(), out.error));
        if (!out.finished)
            return;
        if (name != QFileInfo(picked).fileName())
            statusBar()->showMessage(tr("Added as %1: the workspace has another scene called %2.").arg(name, QFileInfo(picked).fileName()), k_noticeMs);
    }
    m_scenes->setFolder(folder);
    storyboard->setScene(panel, name);
}
