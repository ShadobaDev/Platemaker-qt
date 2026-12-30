// Help → Resources…: what Platemaker carries that is of use outside of it (widgets/resourcesdialog shows and saves it).

#include "mainwindow.hpp"

#include "assistant.hpp"
#include "programfile.hpp"
#include "resourcesdialog.hpp"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QLocale>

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
    QList<ResourcesDialog::File>     sceneScripts{assistant("scene_example.py"), assistant("mannequin.py")};
    QList<ResourcesDialog::Resource> mannequins;
    const auto                       mannequin = [&](const QString& body, const QString& title) {
        const QString name = QStringLiteral("mannequin-") + body;
        const auto    model = assistant(qPrintable(name + QStringLiteral(".glb"))), joints = assistant(qPrintable(name + QStringLiteral(".json")));
        sceneScripts << model << joints;
        const double height = QJsonDocument::fromJson(joints.read())[QStringLiteral("height")].toDouble();
        mannequins << ResourcesDialog::Resource{name, title, tr("%1 m").arg(QLocale().toString(height, 'f', 2)), {model}, QStringLiteral(":/mcp/%1.png").arg(name)};
    };
    mannequin(QStringLiteral("woman"), tr("Woman"));
    mannequin(QStringLiteral("man"), tr("Man"));
    mannequin(QStringLiteral("teen-girl"), tr("Teenage girl"));
    mannequin(QStringLiteral("teen-boy"), tr("Teenage boy"));
    mannequin(QStringLiteral("child"), tr("Child"));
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
           tr("Python scripts that build a room and pose the mannequins in it, alone or in Blender. They need each other: keep them in one folder."),
           sceneScripts}}},
        {tr("Mannequins"), mannequins,
         tr("Jointed figures to draw over, to open in Blender or another 3D program. Free for any use, commercial too, with no credit needed: "
            "<a href=\"https://creativecommons.org/publicdomain/zero/1.0/\">CC0</a>.")},
        {tr("AI assistant"),
         {{QStringLiteral("tools"), tr("The assistant's tools"),
           tr("All an AI assistant can do in Platemaker, as it is told to it. How one is connected: Edit → Preferences… → AI assistant."),
           {file(QStringLiteral("tools.json"), QStringLiteral(":/mcp/tools.json"))}}}},
    };
    ResourcesDialog dialog(subjects, defaultDialogDir(), this);
    connect(&dialog, &ResourcesDialog::saved, this, [this](const QString& path) { logAction(LogLevel::Info, tr("Saved: %1").arg(QDir::toNativeSeparators(path))); });
    dialog.exec();
}
