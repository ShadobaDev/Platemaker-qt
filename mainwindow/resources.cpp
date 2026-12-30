// Help → Resources…: what Platemaker carries that is of use outside of it (widgets/resourcesdialog shows and saves it).

#include "mainwindow.hpp"

#include "assistant.hpp"
#include "programfile.hpp"
#include "resourcesdialog.hpp"

#include <QDir>
#include <QFile>

namespace {

ResourcesDialog::File file(const QString& name, const QString& path)
{
    return {name, [path] {
                QFile from(path);
                return from.open(QIODevice::ReadOnly) ? from.readAll() : QByteArray();
            }};
}

} // namespace

void MainWindow::onShowResources()
{
    const auto script    = [](const char* name) { return file(QLatin1StringView(name), QStringLiteral(":/script/") + QLatin1StringView(name)); };
    const auto assistant = [](const char* name) { return file(QLatin1StringView(name), programFile(QStringLiteral("assistant/") + QLatin1StringView(name))); };
    const QList<ResourcesDialog::Subject> subjects{
        {tr("Script"),
         {{QStringLiteral("schema"), tr("Script schema"),
           tr("What a chapter's script may hold. An XML editor checks a script with it and suggests what comes next; a language model writes one by it."),
           {script("script.xsd")}},
          {QStringLiteral("example"), tr("Example script"), tr("A script that explains itself in its notes, to copy and fill in."), {script("script-format.pmscript.xml")}}}},
        {tr("3D scenes"),
         {{QStringLiteral("guide"), tr("How a scene is made"),
           tr("What a GLB file for the storyboard is to be like: its sizes, its names, versions of a thing, characters. Written for the AI assistant, of use to anybody."),
           {{QStringLiteral("scene-guide.md"), [] { return Assistant::sceneGuide().toUtf8(); }}}},
          {QStringLiteral("scripts"), tr("Scene scripts"),
           tr("Python scripts that build a room and pose the mannequin in it, alone or in Blender. They need each other: keep them in one folder."),
           {assistant("scene_example.py"), assistant("mannequin.py"), assistant("mannequin.json"), assistant("mannequin.glb")}},
          {QStringLiteral("mannequin"), tr("Mannequin"), tr("The jointed figure alone, standing, to open in Blender or another 3D program."), {assistant("mannequin.glb")}}}},
        {tr("AI assistant"),
         {{QStringLiteral("tools"), tr("The assistant's tools"),
           tr("All an AI assistant can do in Platemaker, as it is told to it. How one is connected: Edit → Preferences… → AI assistant."),
           {file(QStringLiteral("tools.json"), QStringLiteral(":/mcp/tools.json"))}}}},
    };
    ResourcesDialog dialog(subjects, defaultDialogDir(), this);
    connect(&dialog, &ResourcesDialog::saved, this, [this](const QString& path) { logAction(LogLevel::Info, tr("Saved: %1").arg(QDir::toNativeSeparators(path))); });
    dialog.exec();
}
