// MainWindow — the AI assistant's tools on the 3D scenes and what the storyboard's panels show of them; see assistant.cpp.

#include "assistant.hpp"
#include "mainwindow.hpp"
#include "mcpserver.hpp"
#include "panelpainter.hpp"
#include "scenestore.hpp"
#include "scriptfile.hpp"
#include "storyboard.hpp"

#include <QBuffer>
#include <QDir>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>

#include <cmath>
#include <exception>

using Assistant::compact;

namespace {

constexpr int    k_pictureSide = 1500;    //!< storyboard_picture's longer side, in pixels: a model scales a larger one down anyway.
constexpr int    k_mostThings  = 300;     //!< Told of one scene.
constexpr double k_toldMetres  = 1000.0;  //!< Parts of a metre a place is told in.

QJsonArray placeOf(const glbsketch::Vec3& p)
{
    QJsonArray out;
    for (const float v : {p.x, p.y, p.z})
        out.append(std::round(double(v) * k_toldMetres) / k_toldMetres);
    return out;
}

//! @p scene as a script's element, its camera in numbers: as a panel's of a frame @p aspect wide by high sees @p model.
QString elementOf(Script::Scene scene, const glbsketch::Scene& model, double aspect)
{
    Storyboard::setShot(scene, Storyboard::shotOf(scene, model, aspect));
    Script::Text panel;
    panel.panel = true;
    panel.scene = scene;
    const QString     written = QString::fromUtf8(Script::write({{}, {{{}, {panel}}}}));
    const qsizetype   from    = written.indexOf(QLatin1StringView("<scene"));
    const qsizetype   panelTo = written.indexOf(QLatin1StringView("</panel>"), from);
    return written.sliced(from, panelTo - from).trimmed();
}

//! The scene element @p xml says; why it is none in @p why.
Script::Scene sceneIn(const QString& xml, QString& why)
{
    const Script::Reading reading = Script::read(QByteArray("<script><page><panel>") + xml.toUtf8() + "</panel></page></script>");
    const QList<Storyboard::Placed> panels = Storyboard::layOut(reading.document);
    if (!reading.error.isEmpty())
        why = QStringLiteral("Not a scene element: %1").arg(reading.error);
    else if (panels.size() != 1 || reading.document.pages[panels[0].page].texts[panels[0].text].scene.file().isEmpty())
        why = QStringLiteral("No scene element with a file in it: <scene file=\"kitchen.glb\" start=\"low\"/>.");
    else if (!reading.problems.isEmpty())
        why = QStringLiteral("Something in the scene element is not as script_schema has it: nothing was drawn.");
    return why.isEmpty() ? reading.document.pages[panels[0].page].texts[panels[0].text].scene : Script::Scene{};
}

} // namespace

void MainWindow::registerAssistantSceneTools()
{
    McpTools& tools = m_assistant->tools();

    tools.bind(QStringLiteral("scenes"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString folder = scenesFolder();
        if (folder.isEmpty())
            return McpTools::text(QStringLiteral("The workspace is not saved yet: scenes are kept in a folder beside its file."), true);

        if (const QString name = a.value("file").toString(); !name.isEmpty()) {
            const SceneStore::Read read = SceneStore::readFile(Storyboard::scenePath(folder, name), name);
            if (!read.model)
                return McpTools::text(read.problem, true);
            QJsonArray  things;
            const auto& objects = read.model->objects();
            for (std::size_t o = 0; o < objects.size() && o < k_mostThings; ++o) {
                QJsonObject thing{{"name", QString::fromStdString(objects[o].name)}, {"from", placeOf(objects[o].box.low)}, {"to", placeOf(objects[o].box.high)}};
                if (!objects[o].version.empty())
                    thing.insert("version", QString::fromStdString(objects[o].version));
                things.append(thing);
            }
            QJsonObject out{{"file", name}, {"things", things}};
            if (objects.size() > k_mostThings)
                out.insert("moreThings", int(objects.size() - k_mostThings));
            return McpTools::text(compact(out));
        }

        QHash<QString, QJsonArray> shown;   // by the scene's file: the projects whose panels show it, and which
        for (const auto& item : m_workspace.projectItems) {
            const Script::Document&         script = m_scripts.document(QString::fromStdString(item.uid));
            const QList<Storyboard::Placed> panels = Storyboard::layOut(script);
            QHash<QString, QJsonArray>      here;
            for (qsizetype p = 0; p < panels.size(); ++p)
                if (const QString file = script.pages[panels[p].page].texts[panels[p].text].scene.file(); !file.isEmpty())
                    here[file].append(p + 1);
            for (auto it = here.cbegin(); it != here.cend(); ++it)
                shown[it.key()].append(QJsonObject{{"project", QString::fromStdString(item.name)}, {"panels", *it}});
        }
        QJsonArray files, missing;
        for (const QString& name : SceneStore::filesIn(folder)) {
            QJsonObject file{{"file", name}};
            if (const QJsonArray by = shown.take(name); !by.isEmpty())
                file.insert("shownBy", by);
            files.append(file);
        }
        for (auto it = shown.cbegin(); it != shown.cend(); ++it)
            missing.append(QJsonObject{{"file", it.key()}, {"shownBy", *it}});
        QJsonObject out{{"folder", folder}, {"scenes", files}};
        if (!missing.isEmpty())
            out.insert("notThere", missing);
        return McpTools::text(compact(out));
    });

    tools.bind(QStringLiteral("storyboard_picture"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        Script::Document script = m_scripts.document(QString::fromStdString(m_workspace.projectItems[std::size_t(i)].uid));
        Script::follow(script, scriptStripOf(i));   // as the author sees it
        const QList<Storyboard::Placed> panels = Storyboard::layOut(script);
        const int first = a.value("panel").toInt() - 1, last = a.value("to").toInt(first + 1) - 1;
        if (first < 0 || last < first || last >= panels.size())
            return McpTools::text(QStringLiteral("No such panels: the script of \"%1\" has %2, counted from 1.").arg(asked).arg(panels.size()), true);

        Script::Text& panel = script.pages[panels[first].page].texts[panels[first].text];
        const bool    tried = a.contains("scene");
        if (tried) {
            QString why = last > first ? QStringLiteral("A scene is tried in one panel: leave out \"to\".") : QString();
            if (why.isEmpty())
                panel.scene = sceneIn(a.value("scene").toString(), why);
            if (!why.isEmpty())
                return McpTools::text(why, true);
        }

        QHash<QString, SceneStore::Read> read;   // each file once
        const auto modelOf = [&](const QString& name) -> const SceneStore::Read& {
            auto it = read.constFind(name);
            if (it == read.cend())
                it = read.insert(name, SceneStore::readFile(Storyboard::scenePath(scenesFolder(), name), name));
            return *it;
        };
        const auto sceneOf = [&](const Script::Text& shown, double width) -> Storyboard::ScenePicture {
            const SceneStore::Read& scene = modelOf(shown.scene.file());
            if (!scene.model)
                return {{}, {}, scene.problem};
            const auto   frame = Storyboard::frameOf(shown);
            const QSizeF size(frame.width, frame.height);
            const QRectF area = Storyboard::areaOf(shown);
            try {
                return {Storyboard::pictureOf(Storyboard::shotOf(shown.scene, *scene.model, area.width() / area.height()), *scene.model, area, size,
                                              int(std::ceil(width)), {.grid = Storyboard::gridOf(shown.scene)}),
                        QRectF({0.0, 0.0}, size), {}};
            } catch (const std::exception&) {   // no memory left for it
                return {{}, {}, tr("%1 is too large for this computer.").arg(shown.scene.file())};
            }
        };
        const QImage picture = Storyboard::pictureOf(script, first, last, k_pictureSide, font(), sceneOf);
        QByteArray   png;
        QBuffer      buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        picture.save(&buffer, "PNG");

        QString said = last > first ? QStringLiteral("Panels %1 to %2 of %3.").arg(first + 1).arg(last + 1).arg(panels.size())
                                    : QStringLiteral("Panel %1 of %2.").arg(first + 1).arg(panels.size());
        if (tried)
            said += QStringLiteral(" The scene was only tried: script_write keeps it.");
        if (last == first && !panel.scene.file().isEmpty()) {
            if (const SceneStore::Read& scene = modelOf(panel.scene.file()); scene.model) {
                const QRectF area = Storyboard::areaOf(panel);
                said += QStringLiteral("\nThe scene as it is drawn, its camera in numbers:\n") + elementOf(panel.scene, *scene.model, area.width() / area.height());
                if (const QStringList missing = Storyboard::missingFrom(panel.scene, *scene.model); !missing.isEmpty())
                    said += QStringLiteral("\nNot in %1: %2.").arg(panel.scene.file(), missing.join(QStringLiteral(", ")));
            } else {
                said += u'\n' + scene.problem;
            }
        }
        return McpTools::image(png, said);
    });
}
